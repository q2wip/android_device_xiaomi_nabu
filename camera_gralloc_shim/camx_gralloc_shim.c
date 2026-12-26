/* SPDX-License-Identifier: Apache-2.0 */
/*
 * libcamx_gralloc_shim.so:
 *   1. Interposes hw_get_module("gralloc", ...) strictly inside
 *      vendor.camera.provider (via LD_PRELOAD) to present a Gralloc 1.0
 *      device backed by minigbm's Gralloc 0.3 module (gralloc.minigbm.so).
 *   2. Interposes libqdMetaData (setMetaData/getMetaData/clearMetaData/
 *      copyMetaData/setMetaDataAndUnmap/getMetaDataAndUnmap) so cros_gralloc_handle buffers succeed without
 *      failing QTI private_handle_t::validate() ('gmsm', numFds=2, numInts=22),
 *      while forwarding real QTI private_handle_t handles via RTLD_NEXT.
 */

#define _GNU_SOURCE
#include "camx_gralloc_shim.h"

#include <dlfcn.h>
#include <signal.h>
#include <sys/ioctl.h>
#include <sys/mman.h>
#include <linux/dma-buf.h>
#include <errno.h>
#include <pthread.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <system/graphics.h>

#ifdef __ANDROID__
#include <android/log.h>
#define SHIM_LOGI(fmt, ...) __android_log_print(ANDROID_LOG_INFO,  "CamxGrallocShim", fmt, ##__VA_ARGS__)
#define SHIM_LOGW(fmt, ...) __android_log_print(ANDROID_LOG_WARN,  "CamxGrallocShim", fmt, ##__VA_ARGS__)
#define SHIM_LOGE(fmt, ...) __android_log_print(ANDROID_LOG_ERROR, "CamxGrallocShim", fmt, ##__VA_ARGS__)
#else
#define SHIM_LOGI(fmt, ...) fprintf(stderr, "[I/CamxGrallocShim] " fmt "\n", ##__VA_ARGS__)
#define SHIM_LOGW(fmt, ...) fprintf(stderr, "[W/CamxGrallocShim] " fmt "\n", ##__VA_ARGS__)
#define SHIM_LOGE(fmt, ...) fprintf(stderr, "[E/CamxGrallocShim] " fmt "\n", ##__VA_ARGS__)
#endif

#define SHIM_EXPORT __attribute__((visibility("default")))

/* =========================================================================
 * 1. Per-handle in-process metadata & ownership store (keyed by cros handle)
 * ========================================================================= */

#define META_SLOTS 256

struct cros_meta_slot {
    bool     in_use;
    uint64_t lru_tick;
    uint32_t handle_id;
    int32_t  primary_fd;
    const native_handle_t *last_ptr;

    /* Gralloc1 allocation/retain tracking */
    bool     owned_by_shim;
    int32_t  ref_count;
    int32_t  requested_format;
    uint64_t producer_usage;
    uint64_t consumer_usage;
    uint32_t layer_count;

    /* libqdMetaData fields */
    uint32_t valid_mask;
    int64_t  vt_timestamp;
    uint8_t  color_metadata[QDMETA_COLOR_METADATA_BYTES];
    int32_t  interlaced;
    uint32_t video_perf_mode;
    uint8_t  ubwc_stats[QDMETA_UBWC_STATS_BYTES];
    struct qti_buffer_dim buffer_dim;
    float    refresh_rate;
    int32_t  color_space;
    int32_t  map_secure_buffer;
    uint32_t s3d_format;
    uint32_t linear_format;
    uint32_t igc;
    uint32_t single_buffer_mode;
    int32_t  s3d_comp;
};

static pthread_mutex_t g_meta_lock = PTHREAD_MUTEX_INITIALIZER;
static struct cros_meta_slot g_meta_slots[META_SLOTS];
static uint64_t g_meta_tick = 1;

static bool slot_matches_cros(const struct cros_meta_slot *s,
                              const struct cros_gralloc_handle_abi *ch) {
    if (!s->in_use) {
        return false;
    }
    if (ch->id != 0) {
        return s->handle_id == ch->id;
    }
    return s->primary_fd == ch->fds[0] && s->last_ptr == (const native_handle_t *)ch;
}

static struct cros_meta_slot *meta_find_locked(const struct cros_gralloc_handle_abi *ch) {
    for (int i = 0; i < META_SLOTS; i++) {
        if (slot_matches_cros(&g_meta_slots[i], ch)) {
            g_meta_slots[i].lru_tick = ++g_meta_tick;
            g_meta_slots[i].last_ptr = (const native_handle_t *)ch;
            return &g_meta_slots[i];
        }
    }
    return NULL;
}

static struct cros_meta_slot *meta_find_or_alloc_locked(const struct cros_gralloc_handle_abi *ch) {
    struct cros_meta_slot *slot = meta_find_locked(ch);
    if (slot) {
        return slot;
    }
    int victim = -1;
    uint64_t oldest = UINT64_MAX;
    for (int i = 0; i < META_SLOTS; i++) {
        if (!g_meta_slots[i].in_use) {
            victim = i;
            break;
        }
        /* Prefer evicting non-owned slots with lowest LRU tick */
        if (!g_meta_slots[i].owned_by_shim && g_meta_slots[i].lru_tick < oldest) {
            oldest = g_meta_slots[i].lru_tick;
            victim = i;
        }
    }
    if (victim < 0) {
        for (int i = 0; i < META_SLOTS; i++) {
            if (g_meta_slots[i].lru_tick < oldest) {
                oldest = g_meta_slots[i].lru_tick;
                victim = i;
            }
        }
    }
    slot = &g_meta_slots[victim];
    memset(slot, 0, sizeof(*slot));
    slot->in_use = true;
    slot->lru_tick = ++g_meta_tick;
    slot->handle_id = ch->id;
    slot->primary_fd = ch->fds[0];
    slot->last_ptr = (const native_handle_t *)ch;
    slot->requested_format = ch->droid_format;
    slot->layer_count = 1;
    return slot;
}

static void meta_evict_locked(const struct cros_gralloc_handle_abi *ch) {
    struct cros_meta_slot *slot = meta_find_locked(ch);
    if (slot) {
        memset(slot, 0, sizeof(*slot));
    }
}

/* =========================================================================
 * 2. libqdMetaData interposer (cros_gralloc_handle + RTLD_NEXT fallback)
 * ========================================================================= */

typedef int (*qd_meta_fn_t)(void *, int, void *);
typedef int (*qd_clear_fn_t)(void *, int);
typedef int (*qd_copy_fn_t)(void *, void *);

static int cros_set_metadata(const struct cros_gralloc_handle_abi *ch, int paramType, void *param) {
    if (!param) {
        return -EINVAL;
    }
    pthread_mutex_lock(&g_meta_lock);
    struct cros_meta_slot *slot = meta_find_or_alloc_locked(ch);
    int rc = 0;
    switch (paramType) {
    case QDMETA_SET_VT_TIMESTAMP:
        memcpy(&slot->vt_timestamp, param, sizeof(slot->vt_timestamp));
        break;
    case QDMETA_COLOR_METADATA:
        memcpy(slot->color_metadata, param, sizeof(slot->color_metadata));
        break;
    case QDMETA_PP_PARAM_INTERLACED:
        memcpy(&slot->interlaced, param, sizeof(slot->interlaced));
        break;
    case QDMETA_SET_VIDEO_PERF_MODE:
        memcpy(&slot->video_perf_mode, param, sizeof(slot->video_perf_mode));
        break;
    case QDMETA_SET_UBWC_CR_STATS_INFO:
        memcpy(slot->ubwc_stats, param, sizeof(slot->ubwc_stats));
        break;
    case QDMETA_UPDATE_BUFFER_GEOMETRY:
        memcpy(&slot->buffer_dim, param, sizeof(slot->buffer_dim));
        break;
    case QDMETA_UPDATE_REFRESH_RATE:
        memcpy(&slot->refresh_rate, param, sizeof(slot->refresh_rate));
        break;
    case QDMETA_UPDATE_COLOR_SPACE:
        memcpy(&slot->color_space, param, sizeof(slot->color_space));
        break;
    case QDMETA_MAP_SECURE_BUFFER:
        memcpy(&slot->map_secure_buffer, param, sizeof(slot->map_secure_buffer));
        break;
    case QDMETA_S3D_FORMAT:
        memcpy(&slot->s3d_format, param, sizeof(slot->s3d_format));
        break;
    case QDMETA_LINEAR_FORMAT:
        memcpy(&slot->linear_format, param, sizeof(slot->linear_format));
        break;
    case QDMETA_SET_IGC:
        memcpy(&slot->igc, param, sizeof(slot->igc));
        break;
    case QDMETA_SET_SINGLE_BUFFER_MODE:
        memcpy(&slot->single_buffer_mode, param, sizeof(slot->single_buffer_mode));
        break;
    case QDMETA_SET_S3D_COMP:
        memcpy(&slot->s3d_comp, param, sizeof(slot->s3d_comp));
        break;
    case QDMETA_SET_GRAPHICS_METADATA:
    case QDMETA_SET_CVP_METADATA:
    case QDMETA_SET_VIDEO_HISTOGRAM_STATS:
    case QDMETA_SET_VIDEO_TS_INFO:
        /* Accepted no-op for optional display/video sideband metadata on minigbm */
        break;
    default:
        SHIM_LOGW("setMetaData: unsupported paramType=0x%x on cros handle id=%u (no-op)",
                  paramType, ch->id);
        break;
    }
    slot->valid_mask |= (uint32_t)paramType;
    pthread_mutex_unlock(&g_meta_lock);
    return rc;
}

static int cros_get_metadata(const struct cros_gralloc_handle_abi *ch, int paramType, void *param) {
    if (!param) {
        return -EINVAL;
    }
    pthread_mutex_lock(&g_meta_lock);
    struct cros_meta_slot *slot = meta_find_locked(ch);
    if (!slot || !(slot->valid_mask & (uint32_t)paramType)) {
        pthread_mutex_unlock(&g_meta_lock);
        return -EINVAL;
    }
    int rc = 0;
    switch (paramType) {
    case QDMETA_SET_VT_TIMESTAMP:
        memcpy(param, &slot->vt_timestamp, sizeof(slot->vt_timestamp));
        break;
    case QDMETA_COLOR_METADATA:
        memcpy(param, slot->color_metadata, sizeof(slot->color_metadata));
        break;
    case QDMETA_PP_PARAM_INTERLACED:
        memcpy(param, &slot->interlaced, sizeof(slot->interlaced));
        break;
    case QDMETA_SET_VIDEO_PERF_MODE:
        memcpy(param, &slot->video_perf_mode, sizeof(slot->video_perf_mode));
        break;
    case QDMETA_SET_UBWC_CR_STATS_INFO:
        memcpy(param, slot->ubwc_stats, sizeof(slot->ubwc_stats));
        break;
    case QDMETA_UPDATE_BUFFER_GEOMETRY:
        memcpy(param, &slot->buffer_dim, sizeof(slot->buffer_dim));
        break;
    case QDMETA_UPDATE_REFRESH_RATE:
        memcpy(param, &slot->refresh_rate, sizeof(slot->refresh_rate));
        break;
    case QDMETA_UPDATE_COLOR_SPACE:
        memcpy(param, &slot->color_space, sizeof(slot->color_space));
        break;
    case QDMETA_MAP_SECURE_BUFFER:
        memcpy(param, &slot->map_secure_buffer, sizeof(slot->map_secure_buffer));
        break;
    case QDMETA_S3D_FORMAT:
        memcpy(param, &slot->s3d_format, sizeof(slot->s3d_format));
        break;
    case QDMETA_LINEAR_FORMAT:
        memcpy(param, &slot->linear_format, sizeof(slot->linear_format));
        break;
    case QDMETA_SET_IGC:
        memcpy(param, &slot->igc, sizeof(slot->igc));
        break;
    case QDMETA_SET_SINGLE_BUFFER_MODE:
        memcpy(param, &slot->single_buffer_mode, sizeof(slot->single_buffer_mode));
        break;
    case QDMETA_SET_S3D_COMP:
        memcpy(param, &slot->s3d_comp, sizeof(slot->s3d_comp));
        break;
    default:
        rc = -EINVAL;
        break;
    }
    pthread_mutex_unlock(&g_meta_lock);
    return rc;
}

SHIM_EXPORT int setMetaData(void *handle, int paramType, void *param) {
    const native_handle_t *nh = (const native_handle_t *)handle;
    if (camx_is_cros_handle(nh)) {
        return cros_set_metadata((const struct cros_gralloc_handle_abi *)nh, paramType, param);
    }
    if (camx_is_qti_handle(nh)) {
        qd_meta_fn_t next = (qd_meta_fn_t)dlsym(RTLD_NEXT, "setMetaData");
        if (next) {
            return next(handle, paramType, param);
        }
    }
    return -EINVAL;
}

SHIM_EXPORT int getMetaData(void *handle, int paramType, void *param) {
    const native_handle_t *nh = (const native_handle_t *)handle;
    if (camx_is_cros_handle(nh)) {
        return cros_get_metadata((const struct cros_gralloc_handle_abi *)nh, paramType, param);
    }
    if (camx_is_qti_handle(nh)) {
        qd_meta_fn_t next = (qd_meta_fn_t)dlsym(RTLD_NEXT, "getMetaData");
        if (next) {
            return next(handle, paramType, param);
        }
    }
    return -EINVAL;
}

SHIM_EXPORT int clearMetaData(void *handle, int paramType) {
    const native_handle_t *nh = (const native_handle_t *)handle;
    if (camx_is_cros_handle(nh)) {
        pthread_mutex_lock(&g_meta_lock);
        struct cros_meta_slot *slot = meta_find_locked((const struct cros_gralloc_handle_abi *)nh);
        if (slot) {
            slot->valid_mask &= ~(uint32_t)paramType;
        }
        pthread_mutex_unlock(&g_meta_lock);
        return 0;
    }
    if (camx_is_qti_handle(nh)) {
        qd_clear_fn_t next = (qd_clear_fn_t)dlsym(RTLD_NEXT, "clearMetaData");
        if (next) {
            return next(handle, paramType);
        }
    }
    return -EINVAL;
}

SHIM_EXPORT int copyMetaData(void *src, void *dst) {
    const native_handle_t *nsrc = (const native_handle_t *)src;
    const native_handle_t *ndst = (const native_handle_t *)dst;
    if (camx_is_cros_handle(nsrc) && camx_is_cros_handle(ndst)) {
        const struct cros_gralloc_handle_abi *csrc = (const struct cros_gralloc_handle_abi *)nsrc;
        const struct cros_gralloc_handle_abi *cdst = (const struct cros_gralloc_handle_abi *)ndst;
        pthread_mutex_lock(&g_meta_lock);
        struct cros_meta_slot *ss = meta_find_locked(csrc);
        if (ss) {
            struct cros_meta_slot *ds = meta_find_or_alloc_locked(cdst);
            ds->valid_mask = ss->valid_mask;
            ds->vt_timestamp = ss->vt_timestamp;
            memcpy(ds->color_metadata, ss->color_metadata, sizeof(ds->color_metadata));
            ds->interlaced = ss->interlaced;
            ds->video_perf_mode = ss->video_perf_mode;
            memcpy(ds->ubwc_stats, ss->ubwc_stats, sizeof(ds->ubwc_stats));
            ds->buffer_dim = ss->buffer_dim;
            ds->refresh_rate = ss->refresh_rate;
            ds->color_space = ss->color_space;
            ds->map_secure_buffer = ss->map_secure_buffer;
            ds->s3d_format = ss->s3d_format;
            ds->linear_format = ss->linear_format;
            ds->igc = ss->igc;
            ds->single_buffer_mode = ss->single_buffer_mode;
            ds->s3d_comp = ss->s3d_comp;
        }
        pthread_mutex_unlock(&g_meta_lock);
        return 0;
    }
    if (camx_is_qti_handle(nsrc) && camx_is_qti_handle(ndst)) {
        qd_copy_fn_t next = (qd_copy_fn_t)dlsym(RTLD_NEXT, "copyMetaData");
        if (next) {
            return next(src, dst);
        }
    }
    return -EINVAL;
}

SHIM_EXPORT int setMetaDataAndUnmap(void *handle, int paramType, void *param) {
    return setMetaData(handle, paramType, param);
}

SHIM_EXPORT int getMetaDataAndUnmap(void *handle, int paramType, void *param) {
    return getMetaData(handle, paramType, param);
}

/* =========================================================================
 * 3. Gralloc 1.0 -> minigbm Gralloc 0.3 bridge
 * ========================================================================= */

#define MAX_DESCRIPTORS 64

struct shim_descriptor {
    bool     in_use;
    uint32_t width;
    uint32_t height;
    int32_t  format;
    uint64_t producer_usage;
    uint64_t consumer_usage;
    uint32_t layer_count;
};

struct shim_gralloc1_device {
    gralloc1_device_t            base;
    const struct gralloc_module_t *g0_mod;
    alloc_device_t               *g0_alloc;
    pthread_mutex_t              desc_lock;
    struct shim_descriptor       descs[MAX_DESCRIPTORS];
};

static pthread_mutex_t g_backend_lock = PTHREAD_MUTEX_INITIALIZER;
static const struct gralloc_module_t *g_injected_g0_mod = NULL;
static const struct gralloc_module_t *g_real_g0_mod = NULL;

SHIM_EXPORT void camx_shim_set_gralloc0_backend(const struct gralloc_module_t *mod) {
    pthread_mutex_lock(&g_backend_lock);
    g_injected_g0_mod = mod;
    pthread_mutex_unlock(&g_backend_lock);
}

static int translate_qti_format_to_minigbm(int32_t req_format, uint32_t *w, uint32_t *h) {
    switch (req_format) {
    case HAL_PIXEL_FORMAT_YCrCb_420_SP:
    case HAL_PIXEL_FORMAT_NV12_ENCODEABLE:
    case HAL_PIXEL_FORMAT_NV21_ZSL:
    case HAL_PIXEL_FORMAT_YCbCr_420_SP_VENUS:
    case HAL_PIXEL_FORMAT_YCbCr_420_SP_VENUS_UBWC:
    case HAL_PIXEL_FORMAT_YCrCb_420_SP_VENUS:
        /* minigbm allocates HAL_PIXEL_FORMAT_YCbCr_420_888 as linear NV12 */
        return HAL_PIXEL_FORMAT_YCbCr_420_888;
    case HAL_PIXEL_FORMAT_YCbCr_420_TP10_UBWC:
    case HAL_PIXEL_FORMAT_YCbCr_420_P010_UBWC:
        return HAL_PIXEL_FORMAT_YCBCR_P010;
    case HAL_PIXEL_FORMAT_RAW10:
        /* Pack 10-bit RAW into linear BLOB when minigbm lacks RAW10 FourCC */
        if (*h > 1) {
            uint64_t bytes = (((uint64_t)(*w) * 10ULL + 7ULL) / 8ULL) * (uint64_t)(*h);
            *w = (uint32_t)((bytes + 63ULL) & ~63ULL);
            *h = 1;
        }
        return HAL_PIXEL_FORMAT_BLOB;
    case HAL_PIXEL_FORMAT_RAW12:
        if (*h > 1) {
            uint64_t bytes = (((uint64_t)(*w) * 12ULL + 7ULL) / 8ULL) * (uint64_t)(*h);
            *w = (uint32_t)((bytes + 63ULL) & ~63ULL);
            *h = 1;
        }
        return HAL_PIXEL_FORMAT_BLOB;
    case HAL_PIXEL_FORMAT_RAW_OPAQUE:
        if (*h > 1) {
            uint64_t bytes = (uint64_t)(*w) * (uint64_t)(*h) * 2ULL;
            *w = (uint32_t)((bytes + 63ULL) & ~63ULL);
            *h = 1;
        }
        return HAL_PIXEL_FORMAT_BLOB;
    default:
        return req_format;
    }
}

static int sanitize_usage_for_minigbm(uint64_t producer, uint64_t consumer) {
    uint64_t combined = producer | consumer;
    /* Strip QTI vendor private bits (UBWC/MM_HEAP/ADSP/UNCACHED) unknown to minigbm */
    combined &= ~QTI_GRALLOC_USAGE_PRIVATE_MASK;
    combined &= ~QTI_GRALLOC_USAGE_PRIVATE_UNCACHED;
    return (int)(combined & 0xFFFFFFFFULL);
}

static struct shim_descriptor *get_desc_locked(struct shim_gralloc1_device *d,
                                               gralloc1_buffer_descriptor_t id) {
    if (id == 0 || id > MAX_DESCRIPTORS) {
        return NULL;
    }
    struct shim_descriptor *desc = &d->descs[id - 1];
    return desc->in_use ? desc : NULL;
}

static void shim_g1_dump(gralloc1_device_t *device, uint32_t *outSize, char *outBuffer) {
    (void)device;
    static const char msg[] = "CamxGrallocShim (Gralloc1 -> minigbm Gralloc0.3)\n";
    uint32_t len = (uint32_t)(sizeof(msg) - 1);
    if (!outBuffer) {
        if (outSize) *outSize = len;
        return;
    }
    if (outSize) {
        uint32_t copy = *outSize < len ? *outSize : len;
        memcpy(outBuffer, msg, copy);
        *outSize = copy;
    }
}

static int32_t shim_g1_create_descriptor(gralloc1_device_t *device,
                                         gralloc1_buffer_descriptor_t *outDescriptor) {
    if (!device || !outDescriptor) {
        return GRALLOC1_ERROR_BAD_DESCRIPTOR;
    }
    struct shim_gralloc1_device *d = (struct shim_gralloc1_device *)device;
    pthread_mutex_lock(&d->desc_lock);
    for (uint32_t i = 0; i < MAX_DESCRIPTORS; i++) {
        if (!d->descs[i].in_use) {
            memset(&d->descs[i], 0, sizeof(d->descs[i]));
            d->descs[i].in_use = true;
            d->descs[i].layer_count = 1;
            *outDescriptor = (gralloc1_buffer_descriptor_t)(i + 1);
            pthread_mutex_unlock(&d->desc_lock);
            return GRALLOC1_ERROR_NONE;
        }
    }
    pthread_mutex_unlock(&d->desc_lock);
    return GRALLOC1_ERROR_NO_RESOURCES;
}

static int32_t shim_g1_destroy_descriptor(gralloc1_device_t *device,
                                          gralloc1_buffer_descriptor_t descriptor) {
    if (!device) {
        return GRALLOC1_ERROR_BAD_DESCRIPTOR;
    }
    struct shim_gralloc1_device *d = (struct shim_gralloc1_device *)device;
    pthread_mutex_lock(&d->desc_lock);
    struct shim_descriptor *desc = get_desc_locked(d, descriptor);
    if (!desc) {
        pthread_mutex_unlock(&d->desc_lock);
        return GRALLOC1_ERROR_BAD_DESCRIPTOR;
    }
    desc->in_use = false;
    pthread_mutex_unlock(&d->desc_lock);
    return GRALLOC1_ERROR_NONE;
}

static int32_t shim_g1_set_dimensions(gralloc1_device_t *device,
                                      gralloc1_buffer_descriptor_t descriptor,
                                      uint32_t width, uint32_t height) {
    struct shim_gralloc1_device *d = (struct shim_gralloc1_device *)device;
    pthread_mutex_lock(&d->desc_lock);
    struct shim_descriptor *desc = get_desc_locked(d, descriptor);
    if (!desc) {
        pthread_mutex_unlock(&d->desc_lock);
        return GRALLOC1_ERROR_BAD_DESCRIPTOR;
    }
    desc->width = width;
    desc->height = height;
    pthread_mutex_unlock(&d->desc_lock);
    return GRALLOC1_ERROR_NONE;
}

static int32_t shim_g1_set_format(gralloc1_device_t *device,
                                  gralloc1_buffer_descriptor_t descriptor,
                                  int32_t format) {
    struct shim_gralloc1_device *d = (struct shim_gralloc1_device *)device;
    pthread_mutex_lock(&d->desc_lock);
    struct shim_descriptor *desc = get_desc_locked(d, descriptor);
    if (!desc) {
        pthread_mutex_unlock(&d->desc_lock);
        return GRALLOC1_ERROR_BAD_DESCRIPTOR;
    }
    desc->format = format;
    pthread_mutex_unlock(&d->desc_lock);
    return GRALLOC1_ERROR_NONE;
}

static int32_t shim_g1_set_producer_usage(gralloc1_device_t *device,
                                          gralloc1_buffer_descriptor_t descriptor,
                                          uint64_t usage) {
    struct shim_gralloc1_device *d = (struct shim_gralloc1_device *)device;
    pthread_mutex_lock(&d->desc_lock);
    struct shim_descriptor *desc = get_desc_locked(d, descriptor);
    if (!desc) {
        pthread_mutex_unlock(&d->desc_lock);
        return GRALLOC1_ERROR_BAD_DESCRIPTOR;
    }
    desc->producer_usage = usage;
    pthread_mutex_unlock(&d->desc_lock);
    return GRALLOC1_ERROR_NONE;
}

static int32_t shim_g1_set_consumer_usage(gralloc1_device_t *device,
                                          gralloc1_buffer_descriptor_t descriptor,
                                          uint64_t usage) {
    struct shim_gralloc1_device *d = (struct shim_gralloc1_device *)device;
    pthread_mutex_lock(&d->desc_lock);
    struct shim_descriptor *desc = get_desc_locked(d, descriptor);
    if (!desc) {
        pthread_mutex_unlock(&d->desc_lock);
        return GRALLOC1_ERROR_BAD_DESCRIPTOR;
    }
    desc->consumer_usage = usage;
    pthread_mutex_unlock(&d->desc_lock);
    return GRALLOC1_ERROR_NONE;
}

static int32_t shim_g1_set_layer_count(gralloc1_device_t *device,
                                       gralloc1_buffer_descriptor_t descriptor,
                                       uint32_t layerCount) {
    struct shim_gralloc1_device *d = (struct shim_gralloc1_device *)device;
    pthread_mutex_lock(&d->desc_lock);
    struct shim_descriptor *desc = get_desc_locked(d, descriptor);
    if (!desc) {
        pthread_mutex_unlock(&d->desc_lock);
        return GRALLOC1_ERROR_BAD_DESCRIPTOR;
    }
    desc->layer_count = layerCount ? layerCount : 1;
    pthread_mutex_unlock(&d->desc_lock);
    return GRALLOC1_ERROR_NONE;
}

static int32_t shim_g1_allocate(gralloc1_device_t *device, uint32_t numDescriptors,
                                const gralloc1_buffer_descriptor_t *descriptors,
                                buffer_handle_t *outBuffers) {
    struct shim_gralloc1_device *d = (struct shim_gralloc1_device *)device;
    if (!d || !d->g0_alloc || !d->g0_alloc->alloc || !descriptors || !outBuffers || numDescriptors == 0) {
        return GRALLOC1_ERROR_BAD_VALUE;
    }

    for (uint32_t i = 0; i < numDescriptors; i++) {
        struct shim_descriptor snap;
        pthread_mutex_lock(&d->desc_lock);
        struct shim_descriptor *desc = get_desc_locked(d, descriptors[i]);
        if (!desc) {
            pthread_mutex_unlock(&d->desc_lock);
            return GRALLOC1_ERROR_BAD_DESCRIPTOR;
        }
        snap = *desc;
        pthread_mutex_unlock(&d->desc_lock);

        uint32_t w = snap.width;
        uint32_t h = snap.height;
        int g0_fmt = translate_qti_format_to_minigbm(snap.format, &w, &h);
        int g0_usage = sanitize_usage_for_minigbm(snap.producer_usage, snap.consumer_usage);
        int stride = 0;
        buffer_handle_t hnd = NULL;

        int rc = d->g0_alloc->alloc(d->g0_alloc, (int)w, (int)h, g0_fmt, g0_usage, &hnd, &stride);
        if (rc != 0 || !hnd) {
            SHIM_LOGE("allocate failed: w=%u h=%u req_fmt=0x%x->0x%x usage=0x%x rc=%d",
                      w, h, snap.format, g0_fmt, g0_usage, rc);
            for (uint32_t j = 0; j < i; j++) {
                d->g0_alloc->free(d->g0_alloc, outBuffers[j]);
                outBuffers[j] = NULL;
            }
            return GRALLOC1_ERROR_NO_RESOURCES;
        }

        if (camx_is_cros_handle(hnd)) {
            pthread_mutex_lock(&g_meta_lock);
            struct cros_meta_slot *slot = meta_find_or_alloc_locked((const struct cros_gralloc_handle_abi *)hnd);
            slot->owned_by_shim = true;
            slot->ref_count = 1;
            slot->requested_format = snap.format;
            slot->producer_usage = snap.producer_usage;
            slot->consumer_usage = snap.consumer_usage;
            slot->layer_count = snap.layer_count;
            pthread_mutex_unlock(&g_meta_lock);
        }
        outBuffers[i] = hnd;
    }
    return GRALLOC1_ERROR_NONE;
}

static int32_t shim_g1_retain(gralloc1_device_t *device, buffer_handle_t buffer) {
    struct shim_gralloc1_device *d = (struct shim_gralloc1_device *)device;
    if (!d || !buffer) {
        return GRALLOC1_ERROR_BAD_HANDLE;
    }
    if (d->g0_mod && d->g0_mod->registerBuffer) {
        int rc = d->g0_mod->registerBuffer(d->g0_mod, buffer);
        if (rc != 0) {
            SHIM_LOGE("retain: registerBuffer failed rc=%d is_cros=%d", rc, camx_is_cros_handle(buffer) ? 1 : 0);
            return GRALLOC1_ERROR_BAD_HANDLE;
        }
    }
    if (camx_is_cros_handle(buffer)) {
        pthread_mutex_lock(&g_meta_lock);
        struct cros_meta_slot *slot = meta_find_or_alloc_locked((const struct cros_gralloc_handle_abi *)buffer);
        slot->ref_count++;
        pthread_mutex_unlock(&g_meta_lock);
    }
    return GRALLOC1_ERROR_NONE;
}

static int32_t shim_g1_import_buffer(gralloc1_device_t *device, const buffer_handle_t rawHandle,
                                     buffer_handle_t *outBuffer) {
    if (!rawHandle || !outBuffer) {
        return GRALLOC1_ERROR_BAD_HANDLE;
    }
    native_handle_t *clone = native_handle_clone(rawHandle);
    if (!clone) {
        return GRALLOC1_ERROR_NO_RESOURCES;
    }
    int32_t err = shim_g1_retain(device, clone);
    if (err != GRALLOC1_ERROR_NONE) {
        native_handle_close(clone);
        native_handle_delete(clone);
        return err;
    }
    *outBuffer = clone;
    return GRALLOC1_ERROR_NONE;
}

static int32_t shim_g1_release(gralloc1_device_t *device, buffer_handle_t buffer) {
    struct shim_gralloc1_device *d = (struct shim_gralloc1_device *)device;
    if (!d || !buffer) {
        return GRALLOC1_ERROR_BAD_HANDLE;
    }
    bool should_free = false;
    bool should_unreg = true;
    if (camx_is_cros_handle(buffer)) {
        const struct cros_gralloc_handle_abi *ch = (const struct cros_gralloc_handle_abi *)buffer;
        pthread_mutex_lock(&g_meta_lock);
        struct cros_meta_slot *slot = meta_find_locked(ch);
        if (slot) {
            if (slot->ref_count > 1) {
                slot->ref_count--;
                should_unreg = !slot->owned_by_shim;
            } else {
                should_free = slot->owned_by_shim;
                should_unreg = !slot->owned_by_shim;
                meta_evict_locked(ch);
            }
        }
        pthread_mutex_unlock(&g_meta_lock);
    }

    if (should_free && d->g0_alloc && d->g0_alloc->free) {
        return d->g0_alloc->free(d->g0_alloc, buffer) == 0 ? GRALLOC1_ERROR_NONE : GRALLOC1_ERROR_BAD_HANDLE;
    }
    if (should_unreg && d->g0_mod && d->g0_mod->unregisterBuffer) {
        return d->g0_mod->unregisterBuffer(d->g0_mod, buffer) == 0 ? GRALLOC1_ERROR_NONE : GRALLOC1_ERROR_BAD_HANDLE;
    }
    return GRALLOC1_ERROR_NONE;
}

static int32_t shim_g1_get_dimensions(gralloc1_device_t *device, buffer_handle_t buffer,
                                      uint32_t *outWidth, uint32_t *outHeight) {
    (void)device;
    if (!camx_is_cros_handle(buffer) || !outWidth || !outHeight) {
        return GRALLOC1_ERROR_BAD_HANDLE;
    }
    const struct cros_gralloc_handle_abi *ch = (const struct cros_gralloc_handle_abi *)buffer;
    *outWidth = ch->width;
    *outHeight = ch->height;
    return GRALLOC1_ERROR_NONE;
}

static int32_t shim_g1_get_format(gralloc1_device_t *device, buffer_handle_t buffer, int32_t *outFormat) {
    (void)device;
    if (!camx_is_cros_handle(buffer) || !outFormat) {
        return GRALLOC1_ERROR_BAD_HANDLE;
    }
    const struct cros_gralloc_handle_abi *ch = (const struct cros_gralloc_handle_abi *)buffer;
    int32_t fmt = ch->droid_format;
    pthread_mutex_lock(&g_meta_lock);
    struct cros_meta_slot *slot = meta_find_locked(ch);
    if (slot && slot->requested_format != 0) {
        fmt = slot->requested_format;
    }
    pthread_mutex_unlock(&g_meta_lock);
    *outFormat = fmt;
    return GRALLOC1_ERROR_NONE;
}

static int32_t shim_g1_get_stride(gralloc1_device_t *device, buffer_handle_t buffer, uint32_t *outStride) {
    (void)device;
    if (!camx_is_cros_handle(buffer) || !outStride) {
        return GRALLOC1_ERROR_BAD_HANDLE;
    }
    const struct cros_gralloc_handle_abi *ch = (const struct cros_gralloc_handle_abi *)buffer;
    *outStride = ch->pixel_stride ? ch->pixel_stride : ch->strides[0];
    return GRALLOC1_ERROR_NONE;
}

static int32_t shim_g1_get_backing_store(gralloc1_device_t *device, buffer_handle_t buffer,
                                         gralloc1_backing_store_t *outStore) {
    (void)device;
    if (!camx_is_cros_handle(buffer) || !outStore) {
        return GRALLOC1_ERROR_BAD_HANDLE;
    }
    const struct cros_gralloc_handle_abi *ch = (const struct cros_gralloc_handle_abi *)buffer;
    *outStore = (gralloc1_backing_store_t)ch->id;
    return GRALLOC1_ERROR_NONE;
}

static int32_t shim_g1_get_consumer_usage(gralloc1_device_t *device, buffer_handle_t buffer, uint64_t *outUsage) {
    (void)device;
    if (!camx_is_cros_handle(buffer) || !outUsage) {
        return GRALLOC1_ERROR_BAD_HANDLE;
    }
    const struct cros_gralloc_handle_abi *ch = (const struct cros_gralloc_handle_abi *)buffer;
    uint64_t usage = (uint64_t)ch->usage;
    pthread_mutex_lock(&g_meta_lock);
    struct cros_meta_slot *slot = meta_find_locked(ch);
    if (slot && slot->consumer_usage != 0) {
        usage = slot->consumer_usage;
    }
    pthread_mutex_unlock(&g_meta_lock);
    *outUsage = usage;
    return GRALLOC1_ERROR_NONE;
}

static int32_t shim_g1_get_producer_usage(gralloc1_device_t *device, buffer_handle_t buffer, uint64_t *outUsage) {
    (void)device;
    if (!camx_is_cros_handle(buffer) || !outUsage) {
        return GRALLOC1_ERROR_BAD_HANDLE;
    }
    const struct cros_gralloc_handle_abi *ch = (const struct cros_gralloc_handle_abi *)buffer;
    uint64_t usage = (uint64_t)ch->usage;
    pthread_mutex_lock(&g_meta_lock);
    struct cros_meta_slot *slot = meta_find_locked(ch);
    if (slot && slot->producer_usage != 0) {
        usage = slot->producer_usage;
    }
    pthread_mutex_unlock(&g_meta_lock);
    *outUsage = usage;
    return GRALLOC1_ERROR_NONE;
}

static int32_t shim_g1_get_layer_count(gralloc1_device_t *device, buffer_handle_t buffer, uint32_t *outLayerCount) {
    (void)device;
    if (!camx_is_cros_handle(buffer) || !outLayerCount) {
        return GRALLOC1_ERROR_BAD_HANDLE;
    }
    const struct cros_gralloc_handle_abi *ch = (const struct cros_gralloc_handle_abi *)buffer;
    uint32_t layers = 1;
    pthread_mutex_lock(&g_meta_lock);
    struct cros_meta_slot *slot = meta_find_locked(ch);
    if (slot && slot->layer_count > 0) {
        layers = slot->layer_count;
    }
    pthread_mutex_unlock(&g_meta_lock);
    *outLayerCount = layers;
    return GRALLOC1_ERROR_NONE;
}

static int32_t shim_g1_get_num_flex_planes(gralloc1_device_t *device, buffer_handle_t buffer, uint32_t *outNumPlanes) {
    (void)device;
    if (!camx_is_cros_handle(buffer) || !outNumPlanes) {
        return GRALLOC1_ERROR_BAD_HANDLE;
    }
    const struct cros_gralloc_handle_abi *ch = (const struct cros_gralloc_handle_abi *)buffer;
    *outNumPlanes = ch->num_planes ? ch->num_planes : 1;
    return GRALLOC1_ERROR_NONE;
}

static int32_t shim_g1_lock(gralloc1_device_t *device, buffer_handle_t buffer,
                            uint64_t producerUsage, uint64_t consumerUsage,
                            const gralloc1_rect_t *accessRegion, void **outData,
                            int32_t acquireFence) {
    struct shim_gralloc1_device *d = (struct shim_gralloc1_device *)device;
    if (!d || !d->g0_mod || !buffer || !outData) {
        if (acquireFence >= 0) close(acquireFence);
        return GRALLOC1_ERROR_BAD_HANDLE;
    }
    int usage = sanitize_usage_for_minigbm(producerUsage, consumerUsage);
    int l = accessRegion ? accessRegion->left : 0;
    int t = accessRegion ? accessRegion->top : 0;
    int w = accessRegion ? accessRegion->width : 0;
    int h = accessRegion ? accessRegion->height : 0;
    if ((w == 0 || h == 0) && camx_is_cros_handle(buffer)) {
        const struct cros_gralloc_handle_abi *ch = (const struct cros_gralloc_handle_abi *)buffer;
        w = (int)ch->width;
        h = (int)ch->height;
    }
    int rc;
    if (d->g0_mod->lockAsync) {
        rc = d->g0_mod->lockAsync(d->g0_mod, buffer, usage, l, t, w, h, outData, acquireFence);
    } else if (d->g0_mod->lock) {
        if (acquireFence >= 0) close(acquireFence);
        rc = d->g0_mod->lock(d->g0_mod, buffer, usage, l, t, w, h, outData);
    } else {
        if (acquireFence >= 0) close(acquireFence);
        return GRALLOC1_ERROR_UNSUPPORTED;
    }
    if (rc != 0) SHIM_LOGE("lock failed rc=%d usage=0x%x w=%d h=%d", rc, usage, w, h);
    return rc == 0 ? GRALLOC1_ERROR_NONE : GRALLOC1_ERROR_UNDEFINED;
}

static int32_t shim_g1_lock_flex(gralloc1_device_t *device, buffer_handle_t buffer,
                                 uint64_t producerUsage, uint64_t consumerUsage,
                                 const gralloc1_rect_t *accessRegion,
                                 struct android_flex_layout *outFlexLayout,
                                 int32_t acquireFence) {
    struct shim_gralloc1_device *d = (struct shim_gralloc1_device *)device;
    if (!d || !d->g0_mod || !buffer || !outFlexLayout) {
        if (acquireFence >= 0) close(acquireFence);
        return GRALLOC1_ERROR_BAD_HANDLE;
    }
    int usage = sanitize_usage_for_minigbm(producerUsage, consumerUsage);
    int l = accessRegion ? accessRegion->left : 0;
    int t = accessRegion ? accessRegion->top : 0;
    int w = accessRegion ? accessRegion->width : 0;
    int h = accessRegion ? accessRegion->height : 0;
    struct android_ycbcr ycbcr;
    memset(&ycbcr, 0, sizeof(ycbcr));
    int rc;
    if (d->g0_mod->lockAsync_ycbcr) {
        rc = d->g0_mod->lockAsync_ycbcr(d->g0_mod, buffer, usage, l, t, w, h, &ycbcr, acquireFence);
    } else if (d->g0_mod->lock_ycbcr) {
        if (acquireFence >= 0) close(acquireFence);
        rc = d->g0_mod->lock_ycbcr(d->g0_mod, buffer, usage, l, t, w, h, &ycbcr);
    } else {
        if (acquireFence >= 0) close(acquireFence);
        return GRALLOC1_ERROR_UNSUPPORTED;
    }
    if (rc != 0) {
        return GRALLOC1_ERROR_UNDEFINED;
    }
    outFlexLayout->format = FLEX_FORMAT_YCbCr;
    outFlexLayout->num_planes = 3;
    if (outFlexLayout->planes) {
        outFlexLayout->planes[0].top_left = (uint8_t *)ycbcr.y;
        outFlexLayout->planes[0].component = FLEX_COMPONENT_Y;
        outFlexLayout->planes[0].h_increment = 1;
        outFlexLayout->planes[0].v_increment = (int32_t)ycbcr.ystride;
        outFlexLayout->planes[1].top_left = (uint8_t *)ycbcr.cb;
        outFlexLayout->planes[1].component = FLEX_COMPONENT_Cb;
        outFlexLayout->planes[1].h_increment = (int32_t)ycbcr.chroma_step;
        outFlexLayout->planes[1].v_increment = (int32_t)ycbcr.cstride;
        outFlexLayout->planes[2].top_left = (uint8_t *)ycbcr.cr;
        outFlexLayout->planes[2].component = FLEX_COMPONENT_Cr;
        outFlexLayout->planes[2].h_increment = (int32_t)ycbcr.chroma_step;
        outFlexLayout->planes[2].v_increment = (int32_t)ycbcr.cstride;
    }
    return GRALLOC1_ERROR_NONE;
}

static int32_t shim_g1_unlock(gralloc1_device_t *device, buffer_handle_t buffer, int32_t *outReleaseFence) {
    struct shim_gralloc1_device *d = (struct shim_gralloc1_device *)device;
    if (!d || !d->g0_mod || !buffer) {
        return GRALLOC1_ERROR_BAD_HANDLE;
    }
    if (outReleaseFence) {
        *outReleaseFence = -1;
    }
    int rc;
    if (d->g0_mod->unlockAsync) {
        int fence = -1;
        rc = d->g0_mod->unlockAsync(d->g0_mod, buffer, &fence);
        if (outReleaseFence) *outReleaseFence = fence;
        else if (fence >= 0) close(fence);
    } else if (d->g0_mod->unlock) {
        rc = d->g0_mod->unlock(d->g0_mod, buffer);
    } else {
        return GRALLOC1_ERROR_UNSUPPORTED;
    }
    return rc == 0 ? GRALLOC1_ERROR_NONE : GRALLOC1_ERROR_UNDEFINED;
}

/* QTI GRALLOC1_FUNCTION_PERFORM (0x1000) bridge for cros_gralloc_handle */
static int32_t shim_g1_perform(gralloc1_device_t *device, int operation, ...) {
    (void)device;
    va_list args;
    va_start(args, operation);
    int32_t rc = GRALLOC1_ERROR_NONE;

    switch (operation) {
    case QTI_PERFORM_GET_STRIDE: {
        int width = va_arg(args, int);
        int format = va_arg(args, int);
        int *stride = va_arg(args, int *);
        (void)format;
        if (!stride) { rc = GRALLOC1_ERROR_BAD_VALUE; break; }
        *stride = (width + 63) & ~63;
        break;
    }
    case QTI_PERFORM_GET_CUSTOM_STRIDE_FROM_HANDLE: {
        buffer_handle_t hnd = va_arg(args, buffer_handle_t);
        int *stride = va_arg(args, int *);
        if (!camx_is_cros_handle(hnd) || !stride) { rc = GRALLOC1_ERROR_BAD_HANDLE; break; }
        const struct cros_gralloc_handle_abi *ch = (const struct cros_gralloc_handle_abi *)hnd;
        *stride = (int)(ch->pixel_stride ? ch->pixel_stride : ch->strides[0]);
        break;
    }
    case QTI_PERFORM_GET_CUSTOM_STRIDE_AND_HEIGHT: {
        buffer_handle_t hnd = va_arg(args, buffer_handle_t);
        int *stride = va_arg(args, int *);
        int *height = va_arg(args, int *);
        if (!camx_is_cros_handle(hnd) || !stride || !height) { rc = GRALLOC1_ERROR_BAD_HANDLE; break; }
        const struct cros_gralloc_handle_abi *ch = (const struct cros_gralloc_handle_abi *)hnd;
        *stride = (int)(ch->pixel_stride ? ch->pixel_stride : ch->strides[0]);
        *height = (int)ch->height;
        break;
    }
    case QTI_PERFORM_GET_ATTRIBUTES: {
        int width = va_arg(args, int);
        int height = va_arg(args, int);
        int format = va_arg(args, int);
        uint64_t p_usage = va_arg(args, uint64_t);
        uint64_t c_usage = va_arg(args, uint64_t);
        int *aligned_w = va_arg(args, int *);
        int *aligned_h = va_arg(args, int *);
        int *tile_enabled = va_arg(args, int *);
        (void)format; (void)p_usage; (void)c_usage;
        if (aligned_w) *aligned_w = (width + 63) & ~63;
        if (aligned_h) *aligned_h = (height + 15) & ~15;
        if (tile_enabled) *tile_enabled = 0; /* Linear only on minigbm */
        break;
    }
    case QTI_PERFORM_GET_COLOR_SPACE_FROM_HANDLE: {
        buffer_handle_t hnd = va_arg(args, buffer_handle_t);
        int *cs = va_arg(args, int *);
        if (!camx_is_cros_handle(hnd) || !cs) { rc = GRALLOC1_ERROR_BAD_HANDLE; break; }
        if (getMetaData((void *)hnd, QDMETA_UPDATE_COLOR_SPACE, cs) != 0) {
            *cs = 0; /* ITU_R_601 default */
        }
        break;
    }
    case QTI_PERFORM_GET_YUV_PLANE_INFO: {
        buffer_handle_t hnd = va_arg(args, buffer_handle_t);
        struct android_ycbcr *ycbcr = va_arg(args, struct android_ycbcr *);
        if (!camx_is_cros_handle(hnd) || !ycbcr) { rc = GRALLOC1_ERROR_BAD_HANDLE; break; }
        const struct cros_gralloc_handle_abi *ch = (const struct cros_gralloc_handle_abi *)hnd;
        memset(ycbcr, 0, sizeof(*ycbcr));
        ycbcr->y = (void *)(uintptr_t)ch->offsets[0];
        ycbcr->cb = (void *)(uintptr_t)(ch->num_planes > 1 ? ch->offsets[1] : (ch->strides[0] * ch->height));
        ycbcr->cr = (void *)(uintptr_t)(ch->num_planes > 2 ? ch->offsets[2] : ((uintptr_t)ycbcr->cb + 1));
        ycbcr->ystride = ch->strides[0];
        ycbcr->cstride = ch->num_planes > 1 ? ch->strides[1] : ch->strides[0];
        ycbcr->chroma_step = (ch->num_planes == 2) ? 2 : 1;
        break;
    }
    case QTI_PERFORM_GET_MAP_SECURE_BUFFER_INFO:
    case QTI_PERFORM_GET_UBWC_FLAG:
    case QTI_PERFORM_GET_INTERLACE_FLAG: {
        buffer_handle_t hnd = va_arg(args, buffer_handle_t);
        int *flag = va_arg(args, int *);
        if (!camx_is_cros_handle(hnd) || !flag) { rc = GRALLOC1_ERROR_BAD_HANDLE; break; }
        *flag = 0; /* Non-secure, non-UBWC linear, non-interlaced */
        break;
    }
    case QTI_PERFORM_GET_BUFFER_SIZE_AND_DIMENSIONS: {
        int width = va_arg(args, int);
        int height = va_arg(args, int);
        int format = va_arg(args, int);
        uint64_t p_usage = va_arg(args, uint64_t);
        uint64_t c_usage = va_arg(args, uint64_t);
        int *aligned_w = va_arg(args, int *);
        int *aligned_h = va_arg(args, int *);
        uint32_t *size = va_arg(args, uint32_t *);
        (void)p_usage; (void)c_usage;
        int aw = (width + 63) & ~63;
        int ah = (height + 15) & ~15;
        if (aligned_w) *aligned_w = aw;
        if (aligned_h) *aligned_h = ah;
        if (size) {
            if (format == HAL_PIXEL_FORMAT_RGBA_8888 || format == HAL_PIXEL_FORMAT_RGBX_8888 ||
                format == HAL_PIXEL_FORMAT_BGRA_8888) {
                *size = (uint32_t)(aw * ah * 4);
            } else if (format == HAL_PIXEL_FORMAT_BLOB) {
                *size = (uint32_t)width;
            } else {
                *size = (uint32_t)((aw * ah * 3) / 2);
            }
        }
        break;
    }
    case QTI_PERFORM_GET_IGC: {
        buffer_handle_t hnd = va_arg(args, buffer_handle_t);
        uint32_t *igc = va_arg(args, uint32_t *);
        if (!camx_is_cros_handle(hnd) || !igc) { rc = GRALLOC1_ERROR_BAD_HANDLE; break; }
        if (getMetaData((void *)hnd, QDMETA_SET_IGC, igc) != 0) *igc = 0;
        break;
    }
    case QTI_PERFORM_SET_IGC: {
        buffer_handle_t hnd = va_arg(args, buffer_handle_t);
        uint32_t igc = va_arg(args, uint32_t);
        if (!camx_is_cros_handle(hnd)) { rc = GRALLOC1_ERROR_BAD_HANDLE; break; }
        setMetaData((void *)hnd, QDMETA_SET_IGC, &igc);
        break;
    }
    case QTI_PERFORM_SET_SINGLE_BUFFER_MODE: {
        buffer_handle_t hnd = va_arg(args, buffer_handle_t);
        uint32_t enable = va_arg(args, uint32_t);
        if (!camx_is_cros_handle(hnd)) { rc = GRALLOC1_ERROR_BAD_HANDLE; break; }
        setMetaData((void *)hnd, QDMETA_SET_SINGLE_BUFFER_MODE, &enable);
        break;
    }
    default:
        SHIM_LOGW("gralloc1 perform: unsupported op=%d", operation);
        rc = GRALLOC1_ERROR_UNSUPPORTED;
        break;
    }

    va_end(args);
    return rc;
}

static void shim_g1_get_capabilities(gralloc1_device_t *device, uint32_t *outCount, int32_t *outCapabilities) {
    (void)device;
    (void)outCapabilities;
    if (outCount) {
        *outCount = 0;
    }
}

#define G1_FN(fn) ((gralloc1_function_pointer_t)(uintptr_t)(fn))

static gralloc1_function_pointer_t shim_g1_get_function(gralloc1_device_t *device, int32_t descriptor) {
    (void)device;
    switch (descriptor) {
    case GRALLOC1_FUNCTION_DUMP:                return G1_FN(shim_g1_dump);
    case GRALLOC1_FUNCTION_CREATE_DESCRIPTOR:   return G1_FN(shim_g1_create_descriptor);
    case GRALLOC1_FUNCTION_DESTROY_DESCRIPTOR:  return G1_FN(shim_g1_destroy_descriptor);
    case GRALLOC1_FUNCTION_SET_CONSUMER_USAGE:  return G1_FN(shim_g1_set_consumer_usage);
    case GRALLOC1_FUNCTION_SET_DIMENSIONS:      return G1_FN(shim_g1_set_dimensions);
    case GRALLOC1_FUNCTION_SET_FORMAT:          return G1_FN(shim_g1_set_format);
    case GRALLOC1_FUNCTION_SET_PRODUCER_USAGE:  return G1_FN(shim_g1_set_producer_usage);
    case GRALLOC1_FUNCTION_SET_LAYER_COUNT:     return G1_FN(shim_g1_set_layer_count);
    case GRALLOC1_FUNCTION_GET_BACKING_STORE:   return G1_FN(shim_g1_get_backing_store);
    case GRALLOC1_FUNCTION_GET_CONSUMER_USAGE:  return G1_FN(shim_g1_get_consumer_usage);
    case GRALLOC1_FUNCTION_GET_DIMENSIONS:      return G1_FN(shim_g1_get_dimensions);
    case GRALLOC1_FUNCTION_GET_FORMAT:          return G1_FN(shim_g1_get_format);
    case GRALLOC1_FUNCTION_GET_PRODUCER_USAGE:  return G1_FN(shim_g1_get_producer_usage);
    case GRALLOC1_FUNCTION_GET_STRIDE:          return G1_FN(shim_g1_get_stride);
    case GRALLOC1_FUNCTION_GET_LAYER_COUNT:     return G1_FN(shim_g1_get_layer_count);
    case GRALLOC1_FUNCTION_ALLOCATE:            return G1_FN(shim_g1_allocate);
    case GRALLOC1_FUNCTION_RETAIN:              return G1_FN(shim_g1_retain);
    case GRALLOC1_FUNCTION_RELEASE:             return G1_FN(shim_g1_release);
    case GRALLOC1_FUNCTION_GET_NUM_FLEX_PLANES: return G1_FN(shim_g1_get_num_flex_planes);
    case GRALLOC1_FUNCTION_LOCK:                return G1_FN(shim_g1_lock);
    case GRALLOC1_FUNCTION_LOCK_FLEX:           return G1_FN(shim_g1_lock_flex);
    case GRALLOC1_FUNCTION_UNLOCK:              return G1_FN(shim_g1_unlock);
    case GRALLOC1_FUNCTION_IMPORT_BUFFER:       return G1_FN(shim_g1_import_buffer);
    case GRALLOC1_FUNCTION_PERFORM:             return G1_FN(shim_g1_perform);
    default:
        SHIM_LOGW("getFunction: unsupported descriptor %d", descriptor);
        return NULL;
    }
}

static int shim_g1_close(struct hw_device_t *dev) {
    if (!dev) {
        return 0;
    }
    struct shim_gralloc1_device *d = (struct shim_gralloc1_device *)dev;
    if (d->g0_alloc && d->g0_alloc->common.close) {
        d->g0_alloc->common.close(&d->g0_alloc->common);
    }
    pthread_mutex_destroy(&d->desc_lock);
    free(d);
    return 0;
}

static int shim_gralloc_open(const struct hw_module_t *module, const char *name,
                             struct hw_device_t **device) {
    (void)name;
    if (!device) {
        return -EINVAL;
    }
    pthread_mutex_lock(&g_backend_lock);
    const struct gralloc_module_t *g0 = g_injected_g0_mod ? g_injected_g0_mod : g_real_g0_mod;
    pthread_mutex_unlock(&g_backend_lock);
    if (!g0 || !g0->common.methods || !g0->common.methods->open) {
        SHIM_LOGE("gralloc0 backend unavailable");
        return -ENODEV;
    }

    alloc_device_t *alloc_dev = NULL;
    int rc = gralloc_open(&g0->common, &alloc_dev);
    if (rc != 0 || !alloc_dev) {
        SHIM_LOGE("gralloc_open on minigbm failed: %d", rc);
        return rc ? rc : -ENODEV;
    }

    struct shim_gralloc1_device *d = (struct shim_gralloc1_device *)calloc(1, sizeof(*d));
    if (!d) {
        gralloc_close(alloc_dev);
        return -ENOMEM;
    }
    d->base.common.tag = HARDWARE_DEVICE_TAG;
    d->base.common.version = GRALLOC_MODULE_API_VERSION_1_0;
    d->base.common.module = (struct hw_module_t *)module;
    d->base.common.close = shim_g1_close;
    d->base.getCapabilities = shim_g1_get_capabilities;
    d->base.getFunction = shim_g1_get_function;
    d->g0_mod = g0;
    d->g0_alloc = alloc_dev;
    pthread_mutex_init(&d->desc_lock, NULL);

    *device = &d->base.common;
    return 0;
}

static struct hw_module_methods_t g_shim_gralloc_methods = {
    .open = shim_gralloc_open,
};

static struct hw_module_t g_shim_gralloc_module = {
    .tag = HARDWARE_MODULE_TAG,
    .module_api_version = GRALLOC_MODULE_API_VERSION_1_0,
    .hal_api_version = HARDWARE_HAL_API_VERSION,
    .id = GRALLOC_HARDWARE_MODULE_ID,
    .name = "CamX Gralloc1-over-minigbm Shim",
    .author = "nabu-ack73",
    .methods = &g_shim_gralloc_methods,
};

typedef int (*hw_get_module_fn_t)(const char *, const struct hw_module_t **);

static hw_get_module_fn_t resolve_next_hw_get_module(void) {
    hw_get_module_fn_t next = (hw_get_module_fn_t)dlsym(RTLD_NEXT, "hw_get_module");
    if (!next || next == hw_get_module) {
        void *lh = dlopen("/vendor/lib64/libhardware.so", RTLD_NOW | RTLD_LOCAL);
        if (!lh) lh = dlopen("libhardware.so", RTLD_NOW | RTLD_LOCAL);
        if (lh) {
            hw_get_module_fn_t cand = (hw_get_module_fn_t)dlsym(lh, "hw_get_module");
            if (cand && cand != hw_get_module) next = cand;
        }
    }
    return (next && next != hw_get_module) ? next : NULL;
}

SHIM_EXPORT int hw_get_module(const char *id, const struct hw_module_t **module) {
    SHIM_LOGI("hw_get_module(id=%s) invoked", id ? id : "(null)");
    if (id && strcmp(id, GRALLOC_HARDWARE_MODULE_ID) == 0 && module) {
        pthread_mutex_lock(&g_backend_lock);
        bool has_injected = (g_injected_g0_mod != NULL);
        const struct gralloc_module_t *cached = g_real_g0_mod;
        pthread_mutex_unlock(&g_backend_lock);

        if (!has_injected && !cached) {
            hw_get_module_fn_t next = resolve_next_hw_get_module();
            if (!next) {
                SHIM_LOGE("hw_get_module(gralloc): failed to resolve libhardware");
                return -ENOSYS;
            }
            const struct hw_module_t *real_mod = NULL;
            int rc = next(id, &real_mod);
            if (rc != 0 || !real_mod) {
                SHIM_LOGE("hw_get_module(gralloc): backend next() rc=%d mod=%p", rc, real_mod);
                return rc ? rc : -ENOENT;
            }
            if (real_mod->module_api_version >= GRALLOC_MODULE_API_VERSION_1_0) {
                SHIM_LOGI("hw_get_module(gralloc): passthrough api=0x%x (%s)",
                          real_mod->module_api_version, real_mod->name ? real_mod->name : "unknown");
                *module = real_mod;
                return 0;
            }
            pthread_mutex_lock(&g_backend_lock);
            g_real_g0_mod = (const struct gralloc_module_t *)real_mod;
            pthread_mutex_unlock(&g_backend_lock);
            SHIM_LOGI("bridging Gralloc 0x%x (%s) -> Gralloc 1.0 for CamX/CHI",
                      real_mod->module_api_version, real_mod->name ? real_mod->name : "unknown");
        }
        *module = &g_shim_gralloc_module;
        return 0;
    }

    hw_get_module_fn_t next = resolve_next_hw_get_module();
    if (!next) {
        SHIM_LOGE("hw_get_module(%s): failed to resolve libhardware", id ? id : "(null)");
        return -ENOSYS;
    }
    return next(id, module);
}

/* =========================================================================
 * 5. Process stability (SIGPIPE) + OpenCL-free CHIGPU CPU copy (pAddr/mmap)
 * ========================================================================= */

#ifdef __ANDROID__
extern void *__loader_dlopen(const char *filename, int flags,
                             const void *caller_addr) __attribute__((weak));
extern void *__loader_dlsym(void *handle, const char *symbol,
                            const void *caller_addr) __attribute__((weak));

__attribute__((constructor))
static void camx_shim_init(void) {
    /* Prevent dumpsys media.camera pipe truncation from killing provider. */
    signal(SIGPIPE, SIG_IGN);
}

typedef void (*chi_node_entry_fn_t)(void *pCallbacks);
typedef int  (*chi_node_proc_req_fn_t)(void *pProcInfo);

static pthread_mutex_t g_gpu_hook_lock = PTHREAD_MUTEX_INITIALIZER;
static void *g_gpu_node_handle = NULL;
static chi_node_entry_fn_t g_real_gpu_node_entry = NULL;
static chi_node_proc_req_fn_t g_real_gpu_proc_request = NULL;
static uint64_t g_gpu_proc_count = 0;

static void shim_dmabuf_sync(int fd, uint64_t flags) {
    if (fd < 0) return;
    struct dma_buf_sync sync_req;
    sync_req.flags = flags;
    (void)ioctl(fd, DMA_BUF_IOCTL_SYNC, &sync_req);
}

static size_t shim_fd_size(int fd) {
    if (fd < 0) return 0;
    off_t sz = lseek(fd, 0, SEEK_END);
    return (sz > 0) ? (size_t)sz : 0;
}

static void shim_sample_stats(const uint8_t *buf, size_t len, uint32_t stride,
                              uint32_t w, uint32_t h, uint32_t *out_min,
                              uint32_t *out_max, uint32_t *out_avg,
                              uint32_t *out_nonzero) {
    uint64_t sum = 0;
    uint32_t mn = 255, mx = 0, cnt = 0, nz = 0;
    for (uint32_t r = 0; r < h; r += 64) {
        for (uint32_t c = 0; c < w; c += 64) {
            size_t off = (size_t)r * stride + c;
            if (off >= len) continue;
            uint8_t v = buf[off];
            sum += v;
            if (v < mn) mn = v;
            if (v > mx) mx = v;
            if (v != 0) nz++;
            cnt++;
        }
    }
    *out_min = cnt ? mn : 0;
    *out_max = cnt ? mx : 0;
    *out_avg = cnt ? (uint32_t)(sum / cnt) : 0;
    *out_nonzero = nz;
}

static int shim_gpu_proc_request(void *pInfo) {
    if (!pInfo) {
        return 5; /* CamxResultEInvalidPointer */
    }
    uint32_t struct_size = *(const uint32_t *)pInfo;
    if (struct_size < 0x58) {
        SHIM_LOGE("CHIGPU cpu: unexpected ChiNodeProcessRequestInfo size=0x%x", struct_size);
        return 1; /* CamxResultEInvalidArg */
    }
    const uint8_t *seq_info = *(const uint8_t *const *)((const uint8_t *)pInfo + 0x18);
    uint16_t seq_num = seq_info ? *(const uint16_t *)(seq_info + 0x318) : 1u;
    if (seq_num == 0u && g_real_gpu_proc_request) {
        return g_real_gpu_proc_request(pInfo);
    }
    uint32_t num_out = *(const uint32_t *)((const uint8_t *)pInfo + 0x20);
    uint8_t **out_bufs = *(uint8_t ***)((uint8_t *)pInfo + 0x28);
    uint32_t num_in  = *(const uint32_t *)((const uint8_t *)pInfo + 0x30);
    uint8_t **in_bufs  = *(uint8_t ***)((uint8_t *)pInfo + 0x38);
    uint8_t *out_bypass = *(uint8_t **)((uint8_t *)pInfo + 0x40);

    uint64_t n = __sync_add_and_fetch(&g_gpu_proc_count, 1);

    for (uint32_t i = 0; i < num_out; i++) {
        if (out_bypass) {
            uint32_t *entry = (uint32_t *)(out_bypass + (size_t)i * 12u);
            entry[1] = 0u; /* bBypass = FALSE */
            entry[2] = 0u;
        }
        if (!in_bufs || !out_bufs || i >= num_in) {
            continue;
        }
        uint8_t *src = in_bufs[i];
        uint8_t *dst = out_bufs[i];
        if (!src || !dst) {
            continue;
        }
        uint32_t in_w   = *(const uint32_t *)(src + 0x08);
        uint32_t in_h   = *(const uint32_t *)(src + 0x0c);
        uint32_t in_st  = *(const uint32_t *)(src + 0x28);
        uint32_t in_sl  = *(const uint32_t *)(src + 0x2c);
        uint32_t out_w  = *(const uint32_t *)(dst + 0x08);
        uint32_t out_h  = *(const uint32_t *)(dst + 0x0c);
        uint32_t out_st = *(const uint32_t *)(dst + 0x28);
        uint32_t out_sl = *(const uint32_t *)(dst + 0x2c);
        uint32_t num_img = *(const uint32_t *)(src + 0x108);
        if (num_img == 0) num_img = 1;
        if (num_img > 4) num_img = 4;

        uint32_t copy_w = in_w < out_w ? in_w : out_w;
        uint32_t copy_h = in_h < out_h ? in_h : out_h;
        if (in_st > 0 && copy_w > in_st) copy_w = in_st;
        if (out_st > 0 && copy_w > out_st) copy_w = out_st;

        for (uint32_t j = 0; j < num_img; j++) {
            const uint8_t *sb = src + 0x128 + (size_t)j * 0x30u;
            const uint8_t *db = dst + 0x128 + (size_t)j * 0x30u;
            int32_t src_fd0 = *(const int32_t *)(sb - 0x14);
            int32_t src_fd1 = *(const int32_t *)(sb - 0x10);
            int32_t dst_fd0 = *(const int32_t *)(db - 0x14);
            int32_t dst_fd1 = *(const int32_t *)(db - 0x10);
            const uint8_t *src_y  = *(const uint8_t *const *)(sb - 0x08);
            const uint8_t *src_uv = *(const uint8_t *const *)(sb + 0x00);
            uint8_t *dst_y  = *(uint8_t *const *)(db - 0x08);
            uint8_t *dst_uv = *(uint8_t *const *)(db + 0x00);

            void *src_map = MAP_FAILED;
            void *dst_map = MAP_FAILED;
            size_t src_sz = 0, dst_sz = 0;

            if ((!src_y || !dst_y) && src_fd0 >= 0 && dst_fd0 >= 0) {
                src_sz = shim_fd_size(src_fd0);
                dst_sz = shim_fd_size(dst_fd0);
                if (src_sz > 0 && dst_sz > 0) {
                    src_map = mmap(NULL, src_sz, PROT_READ, MAP_SHARED, src_fd0, 0);
                    dst_map = mmap(NULL, dst_sz, PROT_READ | PROT_WRITE, MAP_SHARED, dst_fd0, 0);
                }
                if (src_map != MAP_FAILED && dst_map != MAP_FAILED) {
                    shim_dmabuf_sync(src_fd0, DMA_BUF_SYNC_START | DMA_BUF_SYNC_READ);
                    shim_dmabuf_sync(dst_fd0, DMA_BUF_SYNC_START | DMA_BUF_SYNC_WRITE);

                    if (in_st == out_st && in_sl == out_sl) {
                        size_t ncopy = src_sz < dst_sz ? src_sz : dst_sz;
                        memcpy(dst_map, src_map, ncopy);
                    } else {
                        const uint8_t *sy = (const uint8_t *)src_map;
                        uint8_t *dy = (uint8_t *)dst_map;
                        size_t in_y_bytes = (size_t)in_st * (in_sl ? in_sl : in_h);
                        size_t out_y_bytes = (size_t)out_st * (out_sl ? out_sl : out_h);
                        for (uint32_t r = 0; r < copy_h; r++) {
                            if ((size_t)r * in_st + copy_w <= src_sz &&
                                (size_t)r * out_st + copy_w <= dst_sz) {
                                memcpy(dy + (size_t)r * out_st, sy + (size_t)r * in_st, copy_w);
                            }
                        }
                        uint32_t uv_h = copy_h / 2u;
                        for (uint32_t r = 0; r < uv_h; r++) {
                            if (in_y_bytes + (size_t)r * in_st + copy_w <= src_sz &&
                                out_y_bytes + (size_t)r * out_st + copy_w <= dst_sz) {
                                memcpy(dy + out_y_bytes + (size_t)r * out_st,
                                       sy + in_y_bytes + (size_t)r * in_st, copy_w);
                            }
                        }
                    }

                    uint32_t mn = 0, mx = 0, avg = 0, nz = 0;
                    if (n <= 10) {
                        shim_sample_stats((const uint8_t *)src_map, src_sz,
                                          in_st ? in_st : copy_w, copy_w, copy_h,
                                          &mn, &mx, &avg, &nz);
                    }
                    shim_dmabuf_sync(dst_fd0, DMA_BUF_SYNC_END | DMA_BUF_SYNC_WRITE);
                    shim_dmabuf_sync(src_fd0, DMA_BUF_SYNC_END | DMA_BUF_SYNC_READ);

                    if (n <= 10) {
                        SHIM_LOGI("CHIGPU mmap copy #%llu[%u/%u]: in=%ux%u(st=%u,sl=%u,fd=%d,sz=%zu) -> out=%ux%u(st=%u,sl=%u,fd=%d,sz=%zu) Y[min=%u max=%u avg=%u nz=%u]",
                                  (unsigned long long)n, i, j, in_w, in_h, in_st, in_sl, src_fd0, src_sz,
                                  out_w, out_h, out_st, out_sl, dst_fd0, dst_sz, mn, mx, avg, nz);
                    }
                } else {
                    SHIM_LOGW("CHIGPU mmap failed #%llu: src_fd=%d(sz=%zu,map=%p) dst_fd=%d(sz=%zu,map=%p) errno=%d",
                              (unsigned long long)n, src_fd0, src_sz, src_map, dst_fd0, dst_sz, dst_map, errno);
                }
                if (src_map != MAP_FAILED) munmap(src_map, src_sz);
                if (dst_map != MAP_FAILED) munmap(dst_map, dst_sz);
            } else if (src_y && dst_y && copy_w > 0 && copy_h > 0 && in_st > 0 && out_st > 0) {
                shim_dmabuf_sync(src_fd0, DMA_BUF_SYNC_START | DMA_BUF_SYNC_READ);
                shim_dmabuf_sync(dst_fd0, DMA_BUF_SYNC_START | DMA_BUF_SYNC_WRITE);
                if (in_st == out_st) {
                    memcpy(dst_y, src_y, (size_t)in_st * copy_h);
                } else {
                    for (uint32_t r = 0; r < copy_h; r++) {
                        memcpy(dst_y + (size_t)r * out_st, src_y + (size_t)r * in_st, copy_w);
                    }
                }
                if (src_uv && dst_uv) {
                    if (src_fd1 != src_fd0) shim_dmabuf_sync(src_fd1, DMA_BUF_SYNC_START | DMA_BUF_SYNC_READ);
                    if (dst_fd1 != dst_fd0) shim_dmabuf_sync(dst_fd1, DMA_BUF_SYNC_START | DMA_BUF_SYNC_WRITE);
                    uint32_t uv_h = copy_h / 2u;
                    if (in_st == out_st) {
                        memcpy(dst_uv, src_uv, (size_t)in_st * uv_h);
                    } else {
                        for (uint32_t r = 0; r < uv_h; r++) {
                            memcpy(dst_uv + (size_t)r * out_st, src_uv + (size_t)r * in_st, copy_w);
                        }
                    }
                    if (src_fd1 != src_fd0) shim_dmabuf_sync(src_fd1, DMA_BUF_SYNC_END | DMA_BUF_SYNC_READ);
                    if (dst_fd1 != dst_fd0) shim_dmabuf_sync(dst_fd1, DMA_BUF_SYNC_END | DMA_BUF_SYNC_WRITE);
                }
                uint32_t mn = 0, mx = 0, avg = 0, nz = 0;
                if (n <= 10) {
                    shim_sample_stats(src_y, (size_t)in_st * copy_h, in_st, copy_w, copy_h, &mn, &mx, &avg, &nz);
                }
                shim_dmabuf_sync(dst_fd0, DMA_BUF_SYNC_END | DMA_BUF_SYNC_WRITE);
                shim_dmabuf_sync(src_fd0, DMA_BUF_SYNC_END | DMA_BUF_SYNC_READ);
                if (n <= 10) {
                    SHIM_LOGI("CHIGPU pAddr copy #%llu[%u/%u]: in=%ux%u(st=%u,sl=%u,fd=%d) -> out=%ux%u(st=%u,sl=%u,fd=%d) Y[min=%u max=%u avg=%u nz=%u]",
                              (unsigned long long)n, i, j, in_w, in_h, in_st, in_sl, src_fd0,
                              out_w, out_h, out_st, out_sl, dst_fd0, mn, mx, avg, nz);
                }
            } else {
                SHIM_LOGW("CHIGPU skip #%llu[%u/%u]: src_fd=%d dst_fd=%d srcY=%p dstY=%p in=%ux%u(st=%u,sl=%u)",
                          (unsigned long long)n, i, j, src_fd0, dst_fd0, src_y, dst_y, in_w, in_h, in_st, in_sl);
            }
        }
    }

    *(uint32_t *)((uint8_t *)pInfo + 0x54) = 1u;
    return 0; /* CamxResultSuccess */
}

static void shim_gpu_node_entry(void *pCallbacks) {
    if (!g_real_gpu_node_entry || !pCallbacks) {
        return;
    }
    g_real_gpu_node_entry(pCallbacks);
    if (*(const uint32_t *)pCallbacks >= 0x90) {
        void **slots = (void **)pCallbacks;
        pthread_mutex_lock(&g_gpu_hook_lock);
        if (slots[8] && slots[8] != (void *)shim_gpu_proc_request) {
            g_real_gpu_proc_request = (chi_node_proc_req_fn_t)slots[8];
        }
        pthread_mutex_unlock(&g_gpu_hook_lock);
        slots[8] = (void *)shim_gpu_proc_request;
        SHIM_LOGI("CHIGPU ChiNodeEntry hooked: OpenCL-free CPU copy (pAddr+mmap) installed");
    }
}

SHIM_EXPORT void *dlopen(const char *filename, int flags) {
    const void *caller = __builtin_return_address(0);
    void *h = __loader_dlopen ? __loader_dlopen(filename, flags, caller) : NULL;
    if (h && filename && strstr(filename, "com.qti.node.gpu.so") != NULL) {
        pthread_mutex_lock(&g_gpu_hook_lock);
        g_gpu_node_handle = h;
        pthread_mutex_unlock(&g_gpu_hook_lock);
        SHIM_LOGI("dlopen intercepted com.qti.node.gpu.so -> %p", h);
    }
    return h;
}

SHIM_EXPORT void *dlsym(void *handle, const char *symbol) {
    const void *caller = __builtin_return_address(0);
    void *sym = __loader_dlsym ? __loader_dlsym(handle, symbol, caller) : NULL;
    if (sym && handle && symbol && strcmp(symbol, "ChiNodeEntry") == 0) {
        pthread_mutex_lock(&g_gpu_hook_lock);
        bool is_gpu = (handle == g_gpu_node_handle);
        if (is_gpu) {
            g_real_gpu_node_entry = (chi_node_entry_fn_t)sym;
        }
        pthread_mutex_unlock(&g_gpu_hook_lock);
        if (is_gpu) {
            SHIM_LOGI("dlsym intercepted com.qti.node.gpu.so!ChiNodeEntry -> shim");
            return (void *)shim_gpu_node_entry;
        }
    }
    return sym;
}
#endif
