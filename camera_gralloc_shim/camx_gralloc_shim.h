/* SPDX-License-Identifier: Apache-2.0 */
/*
 * Minimal Gralloc1 + libqdMetaData compatibility shim for QTI CamX/CHI
 * running on top of ACK 7.3 minigbm (Gralloc 0.3 + cros_gralloc_handle).
 *
 * Scoped via LD_PRELOAD strictly to service vendor.camera.provider so
 * SurfaceFlinger / HWUI / drm_hwcomposer remain untouched on minigbm.
 */

#ifndef CAMX_GRALLOC_SHIM_H_
#define CAMX_GRALLOC_SHIM_H_

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <cutils/native_handle.h>
#include <hardware/gralloc.h>
#include <hardware/gralloc1.h>

#ifdef __cplusplus
extern "C" {
#endif

/* ---- external/minigbm/cros_gralloc/cros_gralloc_handle.h ABI ---- */
#define CROS_DRV_MAX_PLANES 4
#define CROS_DRV_MAX_FDS    (CROS_DRV_MAX_PLANES + 1)
#define CROS_GRALLOC_MAGIC  0xABCDDCBAu

struct __attribute__((packed)) cros_gralloc_handle_abi {
    native_handle_t base;
    int32_t  fds[CROS_DRV_MAX_FDS];
    uint32_t strides[CROS_DRV_MAX_PLANES];
    uint32_t offsets[CROS_DRV_MAX_PLANES];
    uint32_t sizes[CROS_DRV_MAX_PLANES];
    uint32_t id;
    uint32_t width;
    uint32_t height;
    uint32_t format;          /* DRM FourCC */
    uint32_t tiling;
    uint64_t format_modifier;
    uint64_t use_flags;
    uint32_t magic;
    uint32_t pixel_stride;
    int32_t  droid_format;
    int64_t  usage;
    uint32_t num_planes;
    uint64_t reserved_region_size;
    uint64_t total_size;
};

_Static_assert(sizeof(native_handle_t) == 12, "native_handle_t must be 12 bytes");
_Static_assert(offsetof(struct cros_gralloc_handle_abi, fds) == 0x0c,
               "cros_gralloc_handle::fds[0] must align with private_handle_t::fd (+0x0c)");
_Static_assert(offsetof(struct cros_gralloc_handle_abi, magic) == 0x74,
               "cros_gralloc_handle::magic must be at offset 0x74 (116)");
_Static_assert(sizeof(struct cros_gralloc_handle_abi) == 156,
               "cros_gralloc_handle_abi must be 156 bytes");

#define CROS_GRALLOC_TOTAL_WORDS ((int)((sizeof(struct cros_gralloc_handle_abi) - sizeof(native_handle_t)) / sizeof(int)))

/* ---- QTI private_handle_t validation ABI (verified from nabu libqdMetaData.so @ 0x3320) ---- */
#define QTI_PRIVATE_HANDLE_MAGIC    0x676d736du /* 'gmsm' */
#define QTI_PRIVATE_HANDLE_NUM_FDS  2
#define QTI_PRIVATE_HANDLE_NUM_INTS 22
#define QTI_PRIVATE_HANDLE_MAGIC_OFF 0x14

/* ---- QTI Gralloc1 PERFORM extension (gr_priv_handle.h / gralloc_priv.h) ---- */
#define GRALLOC1_FUNCTION_PERFORM 0x00001000

enum {
    QTI_PERFORM_CREATE_HANDLE_FROM_BUFFER             = 1,
    QTI_PERFORM_GET_STRIDE                            = 2,
    QTI_PERFORM_GET_CUSTOM_STRIDE_FROM_HANDLE         = 3,
    QTI_PERFORM_GET_CUSTOM_STRIDE_AND_HEIGHT          = 4,
    QTI_PERFORM_GET_ATTRIBUTES                        = 5,
    QTI_PERFORM_GET_COLOR_SPACE_FROM_HANDLE           = 6,
    QTI_PERFORM_GET_YUV_PLANE_INFO                    = 7,
    QTI_PERFORM_GET_MAP_SECURE_BUFFER_INFO            = 8,
    QTI_PERFORM_GET_UBWC_FLAG                         = 9,
    QTI_PERFORM_GET_RGB_DATA_ADDRESS                  = 10,
    QTI_PERFORM_GET_IGC                               = 11,
    QTI_PERFORM_SET_IGC                               = 12,
    QTI_PERFORM_SET_SINGLE_BUFFER_MODE                = 13,
    QTI_PERFORM_GET_BUFFER_SIZE_AND_DIMENSIONS        = 14,
    QTI_PERFORM_GET_INTERLACE_FLAG                    = 15,
    QTI_PERFORM_GET_GRAPHICS_METADATA                 = 16,
};

/* ---- QTI private HAL pixel formats & usage flags ---- */
#define HAL_PIXEL_FORMAT_NV12_ENCODEABLE              0x00000102
#define HAL_PIXEL_FORMAT_YCbCr_420_SP_VENUS           0x7FA30C04
#define HAL_PIXEL_FORMAT_YCbCr_420_SP_VENUS_UBWC      0x7FA30C06
#define HAL_PIXEL_FORMAT_YCbCr_420_TP10_UBWC          0x7FA30C09
#define HAL_PIXEL_FORMAT_YCbCr_420_P010_UBWC          0x7FA30C0A
#define HAL_PIXEL_FORMAT_NV21_ZSL                     0x00000113
#define HAL_PIXEL_FORMAT_YCrCb_420_SP_VENUS           0x7FA30C05

#define QTI_GRALLOC_USAGE_PRIVATE_MASK                0xF0000000ULL
#define QTI_GRALLOC_USAGE_PRIVATE_UNCACHED            0x02000000ULL

/* ---- qdMetaData DispParamType / DispFetchParamType (qdMetaData.h) ---- */
enum {
    QDMETA_SET_VT_TIMESTAMP          = 0x0001,
    QDMETA_COLOR_METADATA            = 0x0002,
    QDMETA_PP_PARAM_INTERLACED       = 0x0004,
    QDMETA_SET_VIDEO_PERF_MODE       = 0x0008,
    QDMETA_SET_GRAPHICS_METADATA     = 0x0010,
    QDMETA_SET_UBWC_CR_STATS_INFO    = 0x0040,
    QDMETA_UPDATE_BUFFER_GEOMETRY    = 0x0080,
    QDMETA_UPDATE_REFRESH_RATE       = 0x0100,
    QDMETA_UPDATE_COLOR_SPACE        = 0x0200,
    QDMETA_MAP_SECURE_BUFFER         = 0x0400,
    QDMETA_S3D_FORMAT                = 0x0800,
    QDMETA_LINEAR_FORMAT             = 0x1000,
    QDMETA_SET_IGC                   = 0x2000,
    QDMETA_SET_SINGLE_BUFFER_MODE    = 0x4000,
    QDMETA_SET_S3D_COMP              = 0x8000,
    QDMETA_SET_CVP_METADATA          = 0x00010000,
    QDMETA_SET_VIDEO_HISTOGRAM_STATS = 0x00020000,
    QDMETA_SET_VIDEO_TS_INFO         = 0x00040000,
};

struct qti_buffer_dim {
    int32_t sliceWidth;
    int32_t sliceHeight;
};

/*
 * Exact payload sizes verified from nabu libqdMetaData.so (setMetaDataVa @ 0x26ec/0x2864):
 * - ColorMetaData = 2804 bytes (0xaf4)
 * - UBWCStats[2] (version + bDataValid + pad + uint32_t[32]) * 2 = 272 bytes
 * - GraphicsMetadata = 4096 bytes (0x1000)
 */
#define QDMETA_COLOR_METADATA_BYTES     2804
#define QDMETA_UBWC_STATS_BYTES         272
#define QDMETA_GRAPHICS_META_MAX_BYTES  4096

static inline bool camx_is_cros_handle(const native_handle_t *h) {
    if (!h) {
        return false;
    }
    if (h->version != (int)sizeof(native_handle_t)) {
        return false;
    }
    if (h->numFds <= 0 || h->numFds > CROS_DRV_MAX_FDS) {
        return false;
    }
    if ((h->numFds + h->numInts) != CROS_GRALLOC_TOTAL_WORDS) {
        return false;
    }
    const struct cros_gralloc_handle_abi *ch = (const struct cros_gralloc_handle_abi *)h;
    return ch->magic == CROS_GRALLOC_MAGIC;
}

static inline bool camx_is_qti_handle(const native_handle_t *h) {
    if (!h) {
        return false;
    }
    if (h->version != (int)sizeof(native_handle_t)) {
        return false;
    }
    if (h->numFds != QTI_PRIVATE_HANDLE_NUM_FDS || h->numInts != QTI_PRIVATE_HANDLE_NUM_INTS) {
        return false;
    }
    uint32_t magic = 0;
    const uint8_t *raw = (const uint8_t *)h;
    magic = ((uint32_t)raw[QTI_PRIVATE_HANDLE_MAGIC_OFF + 0]) |
            ((uint32_t)raw[QTI_PRIVATE_HANDLE_MAGIC_OFF + 1] << 8) |
            ((uint32_t)raw[QTI_PRIVATE_HANDLE_MAGIC_OFF + 2] << 16) |
            ((uint32_t)raw[QTI_PRIVATE_HANDLE_MAGIC_OFF + 3] << 24);
    return magic == QTI_PRIVATE_HANDLE_MAGIC;
}

/* Optional test hook: inject a mock Gralloc 0.3 module when running standalone tests */
void camx_shim_set_gralloc0_backend(const struct gralloc_module_t *mod);

/* Exported libqdMetaData interposer entrypoints */
int setMetaData(void *handle, int paramType, void *param);
int getMetaData(void *handle, int paramType, void *param);
int clearMetaData(void *handle, int paramType);
int copyMetaData(void *src, void *dst);
int setMetaDataAndUnmap(void *handle, int paramType, void *param);
int getMetaDataAndUnmap(void *handle, int paramType, void *param);

#ifdef __cplusplus
}
#endif

#endif /* CAMX_GRALLOC_SHIM_H_ */
