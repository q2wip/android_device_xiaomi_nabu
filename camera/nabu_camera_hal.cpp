// SPDX-License-Identifier: Apache-2.0
//
// S59 camera3 prototype for the mainline SM8150 CAMSS graph on nabu.
//
// The HAL owns the media graph, captures packed RAW10 from the VFE RDI video
// node, performs a small software bilinear debayer, scales to the requested
// camera3 stream, and encodes BLOB streams with libjpeg.  It intentionally
// exposes the LIMITED capability set only.  AE/AWB/AF controls are metadata
// placeholders in this first bring-up step; see README.md for the exact scope.

#define LOG_TAG "camera.nabu"

#include <android/log.h>
#include <hardware/camera3.h>
#include <hardware/camera_common.h>
#include <hardware/gralloc.h>
#include <hardware/hardware.h>
#include <sync/sync.h>
#include <system/camera_metadata.h>
#include <system/graphics.h>

#include <linux/media.h>
#include <linux/v4l2-subdev.h>
#include <linux/videodev2.h>
#include <fcntl.h>
#include <poll.h>
#include <sys/ioctl.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <sys/sysmacros.h>
#include <time.h>
#include <unistd.h>

#include <cstdio>
#include <jpeglib.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <cerrno>
#include <condition_variable>
#include <deque>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

namespace {

constexpr int kMaxCameras = 2;
constexpr int kMaxOutputs = 2;
constexpr int kRawBufferCount = 4;
constexpr int kCaptureTimeoutMs = 3000;
constexpr int kFenceTimeoutMs = 2000;
constexpr int32_t kMaxJpegBufferSize = 8 * 1024 * 1024;
// Camera3Device::kMinJpegBufferSize is 256 KiB plus the 8-byte AIDL
// CameraBlob footer (camera3_jpeg_blob_v2 layout: uint32 id + uint32 size).
constexpr int32_t kCameraBlobFooterSize = 8;
constexpr int32_t kMinJpegBufferSize = 256 * 1024 + kCameraBlobFooterSize;
constexpr uint32_t kCameraBlobJpegId = 0x00FF;  // CAMERA3_JPEG_BLOB_ID

struct CameraConfig {
    int id;
    const char* sensor;
    const char* csiphy;
    const char* csid;
    const char* rdi;
    const char* video;
    int source_width;
    int source_height;
    int pixel_array_width;
    int pixel_array_height;
    int facing;
    int orientation;
};

// Entity names and the two paths are taken from the device-read media graph in
// reports/bringup/runtime/S7/raw/S59-camera-graph.log.  Numeric entity IDs are
// deliberately not hard-coded: every open resolves names through /dev/media0.
constexpr CameraConfig kConfigs[kMaxCameras] = {
    // 2080x1170 / 1640x1232 are the modes actually selected by the two
    // drivers in S59-camera-rear2.log / S59-camera-front3.log (2-lane DTS for
    // ov8856 only exposes 1640x1232, not the 4-lane 1632x1224 mode).
    {0, "ov13b10 4-0010", "msm_csiphy0", "msm_csid0", "msm_vfe0_rdi0", "msm_vfe0_video0",
     2080, 1170, 4208, 3120, CAMERA_FACING_BACK, 0},
    {1, "ov8856 5-0010", "msm_csiphy1", "msm_csid1", "msm_vfe1_rdi0", "msm_vfe1_video0",
     1640, 1232, 3264, 2448, CAMERA_FACING_FRONT, 0},
};

class MetadataBuilder {
  public:
    MetadataBuilder() : metadata_(allocate_camera_metadata(96, 8192)) {}
    ~MetadataBuilder() {
        if (metadata_ != nullptr) free_camera_metadata(metadata_);
    }

    MetadataBuilder(const MetadataBuilder&) = delete;
    MetadataBuilder& operator=(const MetadataBuilder&) = delete;

    template <typename T, size_t N>
    bool Add(uint32_t tag, const T (&values)[N]) {
        return Add(tag, values, N);
    }

    template <typename T>
    bool AddOne(uint32_t tag, T value) {
        return Add(tag, &value, 1);
    }

    bool Add(uint32_t tag, const uint8_t* values, size_t count) {
        return metadata_ != nullptr &&
               add_camera_metadata_entry(metadata_, tag, values, count) == 0;
    }
    bool Add(uint32_t tag, const int32_t* values, size_t count) {
        return metadata_ != nullptr &&
               add_camera_metadata_entry(metadata_, tag, values, count) == 0;
    }
    bool Add(uint32_t tag, const int64_t* values, size_t count) {
        return metadata_ != nullptr &&
               add_camera_metadata_entry(metadata_, tag, values, count) == 0;
    }
    bool Add(uint32_t tag, const float* values, size_t count) {
        return metadata_ != nullptr &&
               add_camera_metadata_entry(metadata_, tag, values, count) == 0;
    }
    bool Add(uint32_t tag, const camera_metadata_rational_t* values, size_t count) {
        return metadata_ != nullptr &&
               add_camera_metadata_entry(metadata_, tag, values, count) == 0;
    }

    camera_metadata_t* Release() {
        if (metadata_ != nullptr && sort_camera_metadata(metadata_) != 0) {
            free_camera_metadata(metadata_);
            metadata_ = nullptr;
            return nullptr;
        }
        camera_metadata_t* out = metadata_;
        metadata_ = nullptr;
        return out;
    }

  private:
    camera_metadata_t* metadata_;
};

struct StreamFormatEntry {
    int32_t format;
    int32_t width;
    int32_t height;
};

constexpr StreamFormatEntry kStreamFormats[] = {
    {HAL_PIXEL_FORMAT_YCbCr_420_888, 640, 480},
    {HAL_PIXEL_FORMAT_YCbCr_420_888, 1280, 720},
    // SurfaceView/SurfaceTexture preview normally asks for PRIV/IMPLEMENTATION_DEFINED.
    {HAL_PIXEL_FORMAT_IMPLEMENTATION_DEFINED, 640, 480},
    {HAL_PIXEL_FORMAT_IMPLEMENTATION_DEFINED, 1280, 720},
    // Aperture defaults to AspectRatioStrategy(4:3, FALLBACK_RULE_AUTO) and
    // picks the highest advertised 4:3 JPEG size if one exists.  Deliberately
    // do not advertise a 640x480 BLOB entry: without a 4:3 JPEG candidate its
    // AUTO fallback selects the highest advertised JPEG size, i.e. the native
    // 2080x1170 (rear) / 1640x1232 (front, itself 4:3) still size.
    {HAL_PIXEL_FORMAT_BLOB, 1280, 720},
};

camera_metadata_t* BuildStaticMetadata(const CameraConfig& cfg) {
    MetadataBuilder m;
    bool ok = true;

    const uint8_t hardware_level = ANDROID_INFO_SUPPORTED_HARDWARE_LEVEL_LIMITED;
    ok &= m.AddOne(ANDROID_INFO_SUPPORTED_HARDWARE_LEVEL, hardware_level);

    const uint8_t capabilities[] = {
        ANDROID_REQUEST_AVAILABLE_CAPABILITIES_BACKWARD_COMPATIBLE,
    };
    ok &= m.Add(ANDROID_REQUEST_AVAILABLE_CAPABILITIES, capabilities);
    const uint8_t pipeline_depth = 1;
    ok &= m.AddOne(ANDROID_REQUEST_PIPELINE_DEPTH, pipeline_depth);
    const int32_t partial_count = 1;
    ok &= m.AddOne(ANDROID_REQUEST_PARTIAL_RESULT_COUNT, partial_count);
    const int32_t max_streams[] = {0, kMaxOutputs, kMaxOutputs};
    ok &= m.Add(ANDROID_REQUEST_MAX_NUM_OUTPUT_STREAMS, max_streams);

    const uint8_t cfa = ANDROID_SENSOR_INFO_COLOR_FILTER_ARRANGEMENT_GRBG;
    ok &= m.AddOne(ANDROID_SENSOR_INFO_COLOR_FILTER_ARRANGEMENT, cfa);
    const int32_t active[] = {0, 0, cfg.pixel_array_width, cfg.pixel_array_height};
    ok &= m.Add(ANDROID_SENSOR_INFO_ACTIVE_ARRAY_SIZE, active);
    const int32_t pixel_array[] = {cfg.pixel_array_width, cfg.pixel_array_height};
    ok &= m.Add(ANDROID_SENSOR_INFO_PIXEL_ARRAY_SIZE, pixel_array);
    const float physical_size[] = {
        cfg.pixel_array_width * 0.00134f,
        cfg.pixel_array_height * 0.00134f,
    };
    ok &= m.Add(ANDROID_SENSOR_INFO_PHYSICAL_SIZE, physical_size);
    const int64_t exposure_range[] = {100000, 1000000000};
    ok &= m.Add(ANDROID_SENSOR_INFO_EXPOSURE_TIME_RANGE, exposure_range);
    const int64_t max_frame_duration = 1000000000;
    ok &= m.AddOne(ANDROID_SENSOR_INFO_MAX_FRAME_DURATION, max_frame_duration);
    const int32_t sensitivity_range[] = {100, 1600};
    ok &= m.Add(ANDROID_SENSOR_INFO_SENSITIVITY_RANGE, sensitivity_range);
    const int32_t max_analog_sensitivity = 1600;
    ok &= m.AddOne(ANDROID_SENSOR_MAX_ANALOG_SENSITIVITY, max_analog_sensitivity);
    const int32_t white_level = 1023;
    ok &= m.AddOne(ANDROID_SENSOR_INFO_WHITE_LEVEL, white_level);
    const uint8_t timestamp_source = ANDROID_SENSOR_INFO_TIMESTAMP_SOURCE_UNKNOWN;
    ok &= m.AddOne(ANDROID_SENSOR_INFO_TIMESTAMP_SOURCE, timestamp_source);
    const int32_t sensor_orientation = cfg.orientation;
    ok &= m.AddOne(ANDROID_SENSOR_ORIENTATION, sensor_orientation);

    // camera_info.facing uses CAMERA_FACING_BACK=0/FRONT=1, while the
    // camera2 metadata enum is inverted (FRONT=0/BACK=1).
    const uint8_t lens_facing = cfg.facing == CAMERA_FACING_BACK
                                    ? ANDROID_LENS_FACING_BACK
                                    : ANDROID_LENS_FACING_FRONT;
    ok &= m.AddOne(ANDROID_LENS_FACING, lens_facing);
    const float apertures[] = {1.8f};
    ok &= m.Add(ANDROID_LENS_INFO_AVAILABLE_APERTURES, apertures);
    const float filter_densities[] = {0.0f};
    ok &= m.Add(ANDROID_LENS_INFO_AVAILABLE_FILTER_DENSITIES, filter_densities);
    const float focal_lengths[] = {4.0f};
    ok &= m.Add(ANDROID_LENS_INFO_AVAILABLE_FOCAL_LENGTHS, focal_lengths);
    const float minimum_focus = 0.0f;
    ok &= m.AddOne(ANDROID_LENS_INFO_MINIMUM_FOCUS_DISTANCE, minimum_focus);

    const uint8_t ae_modes[] = {ANDROID_CONTROL_AE_MODE_OFF, ANDROID_CONTROL_AE_MODE_ON};
    ok &= m.Add(ANDROID_CONTROL_AE_AVAILABLE_MODES, ae_modes);
    const int32_t ae_compensation_range[] = {0, 0};
    ok &= m.Add(ANDROID_CONTROL_AE_COMPENSATION_RANGE, ae_compensation_range);
    const int32_t compensation_step_numerator = 0;
    const int32_t compensation_step_denominator = 1;
    const camera_metadata_rational compensation_step[] = {
        {compensation_step_numerator, compensation_step_denominator},
    };
    ok &= m.Add(ANDROID_CONTROL_AE_COMPENSATION_STEP, compensation_step);
    const int32_t fps_ranges[] = {15, 30, 30, 30};
    ok &= m.Add(ANDROID_CONTROL_AE_AVAILABLE_TARGET_FPS_RANGES, fps_ranges);
    const uint8_t antibanding[] = {ANDROID_CONTROL_AE_ANTIBANDING_MODE_OFF};
    ok &= m.Add(ANDROID_CONTROL_AE_AVAILABLE_ANTIBANDING_MODES, antibanding);
    const uint8_t ae_lock[] = {0};
    ok &= m.Add(ANDROID_CONTROL_AE_LOCK_AVAILABLE, ae_lock);

    const uint8_t af_modes[] = {ANDROID_CONTROL_AF_MODE_OFF};
    ok &= m.Add(ANDROID_CONTROL_AF_AVAILABLE_MODES, af_modes);
    const uint8_t awb_modes[] = {ANDROID_CONTROL_AWB_MODE_OFF, ANDROID_CONTROL_AWB_MODE_AUTO};
    ok &= m.Add(ANDROID_CONTROL_AWB_AVAILABLE_MODES, awb_modes);
    const uint8_t awb_lock[] = {0};
    ok &= m.Add(ANDROID_CONTROL_AWB_LOCK_AVAILABLE, awb_lock);
    const uint8_t control_modes[] = {ANDROID_CONTROL_MODE_OFF, ANDROID_CONTROL_MODE_AUTO};
    ok &= m.Add(ANDROID_CONTROL_AVAILABLE_MODES, control_modes);
    const uint8_t scene_modes[] = {ANDROID_CONTROL_SCENE_MODE_DISABLED};
    ok &= m.Add(ANDROID_CONTROL_AVAILABLE_SCENE_MODES, scene_modes);
    const uint8_t effects[] = {ANDROID_CONTROL_EFFECT_MODE_OFF};
    ok &= m.Add(ANDROID_CONTROL_AVAILABLE_EFFECTS, effects);
    const uint8_t video_stabilization[] = {ANDROID_CONTROL_VIDEO_STABILIZATION_MODE_OFF};
    ok &= m.Add(ANDROID_CONTROL_AVAILABLE_VIDEO_STABILIZATION_MODES,
                video_stabilization);
    const int32_t max_regions[] = {0, 0, 0};
    ok &= m.Add(ANDROID_CONTROL_MAX_REGIONS, max_regions);

    const uint8_t aberration[] = {ANDROID_COLOR_CORRECTION_ABERRATION_MODE_OFF};
    ok &= m.Add(ANDROID_COLOR_CORRECTION_AVAILABLE_ABERRATION_MODES, aberration);
    const uint8_t edge_modes[] = {ANDROID_EDGE_MODE_OFF};
    ok &= m.Add(ANDROID_EDGE_AVAILABLE_EDGE_MODES, edge_modes);
    const uint8_t noise_modes[] = {ANDROID_NOISE_REDUCTION_MODE_OFF};
    ok &= m.Add(ANDROID_NOISE_REDUCTION_AVAILABLE_NOISE_REDUCTION_MODES,
                noise_modes);
    const uint8_t shading_modes[] = {ANDROID_SHADING_MODE_OFF};
    ok &= m.Add(ANDROID_SHADING_AVAILABLE_MODES, shading_modes);
    const uint8_t tonemap_modes[] = {ANDROID_TONEMAP_MODE_FAST};
    ok &= m.Add(ANDROID_TONEMAP_AVAILABLE_TONE_MAP_MODES, tonemap_modes);
    const int32_t max_curve = 0;
    ok &= m.AddOne(ANDROID_TONEMAP_MAX_CURVE_POINTS, max_curve);
    const uint8_t face_modes[] = {ANDROID_STATISTICS_FACE_DETECT_MODE_OFF};
    ok &= m.Add(ANDROID_STATISTICS_INFO_AVAILABLE_FACE_DETECT_MODES, face_modes);
    const int32_t max_faces = 0;
    ok &= m.AddOne(ANDROID_STATISTICS_INFO_MAX_FACE_COUNT, max_faces);
    const uint8_t flash = 0;
    ok &= m.AddOne(ANDROID_FLASH_INFO_AVAILABLE, flash);
    ok &= m.AddOne(ANDROID_JPEG_MAX_SIZE, kMaxJpegBufferSize);

    const int32_t available_formats[] = {
        HAL_PIXEL_FORMAT_YCbCr_420_888,
        HAL_PIXEL_FORMAT_IMPLEMENTATION_DEFINED,
        HAL_PIXEL_FORMAT_BLOB,
    };
    ok &= m.Add(ANDROID_SCALER_AVAILABLE_FORMATS, available_formats);
    const float max_zoom = 1.0f;
    ok &= m.AddOne(ANDROID_SCALER_AVAILABLE_MAX_DIGITAL_ZOOM, max_zoom);
    const uint8_t cropping = ANDROID_SCALER_CROPPING_TYPE_CENTER_ONLY;
    ok &= m.AddOne(ANDROID_SCALER_CROPPING_TYPE, cropping);

    std::vector<int32_t> stream_config;
    std::vector<int64_t> min_durations;
    std::vector<int64_t> stall_durations;
    std::vector<int32_t> jpeg_sizes;
    auto add_duration_entry = [&](int32_t format, int32_t width, int32_t height) {
        stream_config.insert(stream_config.end(), {
            format, width, height,
            ANDROID_SCALER_AVAILABLE_STREAM_CONFIGURATIONS_OUTPUT,
        });
        const int64_t frame_duration =
            format == HAL_PIXEL_FORMAT_BLOB ? 100000000 : 33333333;
        const int64_t stall_duration =
            format == HAL_PIXEL_FORMAT_BLOB ? 100000000 : 0;
        min_durations.insert(min_durations.end(),
                             {static_cast<int64_t>(format),
                              static_cast<int64_t>(width),
                              static_cast<int64_t>(height), frame_duration});
        stall_durations.insert(stall_durations.end(),
                               {static_cast<int64_t>(format),
                                static_cast<int64_t>(width),
                                static_cast<int64_t>(height), stall_duration});
        if (format == HAL_PIXEL_FORMAT_BLOB) {
            jpeg_sizes.push_back(width);
            jpeg_sizes.push_back(height);
        }
    };
    for (const auto& entry : kStreamFormats) {
        add_duration_entry(entry.format, entry.width, entry.height);
    }
    // Advertise 1080p only when the active sensor mode can downscale without
    // upsampling (rear 2080x1170 qualifies; front 1640x1232 does not).
    if (cfg.source_width >= 1920 && cfg.source_height >= 1080) {
        add_duration_entry(HAL_PIXEL_FORMAT_YCbCr_420_888, 1920, 1080);
        add_duration_entry(HAL_PIXEL_FORMAT_IMPLEMENTATION_DEFINED, 1920, 1080);
        add_duration_entry(HAL_PIXEL_FORMAT_BLOB, 1920, 1080);
    }
    // Native still sizes are deliberately added as BLOB-only entries.
    add_duration_entry(HAL_PIXEL_FORMAT_BLOB, cfg.source_width, cfg.source_height);
    ok &= m.Add(ANDROID_SCALER_AVAILABLE_STREAM_CONFIGURATIONS,
                stream_config.data(), stream_config.size());
    ok &= m.Add(ANDROID_SCALER_AVAILABLE_MIN_FRAME_DURATIONS,
                min_durations.data(), min_durations.size());
    ok &= m.Add(ANDROID_SCALER_AVAILABLE_STALL_DURATIONS,
                stall_durations.data(), stall_durations.size());
    ok &= m.Add(ANDROID_SCALER_AVAILABLE_JPEG_SIZES,
                jpeg_sizes.data(), jpeg_sizes.size());
    std::vector<int64_t> jpeg_durations;
    for (size_t i = 0; i + 1 < jpeg_sizes.size(); i += 2) {
        jpeg_durations.insert(jpeg_durations.end(),
                              {HAL_PIXEL_FORMAT_BLOB, jpeg_sizes[i],
                               jpeg_sizes[i + 1], 100000000});
    }
    ok &= m.Add(ANDROID_SCALER_AVAILABLE_JPEG_MIN_DURATIONS,
                jpeg_durations.data(), jpeg_durations.size());

    const int32_t request_keys[] = {
        ANDROID_COLOR_CORRECTION_ABERRATION_MODE,
        ANDROID_CONTROL_AE_LOCK,
        ANDROID_CONTROL_AE_MODE,
        ANDROID_CONTROL_AE_TARGET_FPS_RANGE,
        ANDROID_CONTROL_AF_MODE,
        ANDROID_CONTROL_AWB_LOCK,
        ANDROID_CONTROL_AWB_MODE,
        ANDROID_CONTROL_CAPTURE_INTENT,
        ANDROID_CONTROL_EFFECT_MODE,
        ANDROID_CONTROL_MODE,
        ANDROID_CONTROL_SCENE_MODE,
        ANDROID_CONTROL_VIDEO_STABILIZATION_MODE,
        ANDROID_EDGE_MODE,
        ANDROID_JPEG_ORIENTATION,
        ANDROID_JPEG_QUALITY,
        ANDROID_NOISE_REDUCTION_MODE,
        ANDROID_SENSOR_EXPOSURE_TIME,
        ANDROID_SENSOR_SENSITIVITY,
        ANDROID_SHADING_MODE,
        ANDROID_TONEMAP_MODE,
    };
    ok &= m.Add(ANDROID_REQUEST_AVAILABLE_REQUEST_KEYS, request_keys);
    const int32_t result_keys[] = {
        ANDROID_CONTROL_AE_STATE,
        ANDROID_CONTROL_AF_STATE,
        ANDROID_CONTROL_AWB_STATE,
        ANDROID_LENS_STATE,
        ANDROID_SENSOR_TIMESTAMP,
    };
    ok &= m.Add(ANDROID_REQUEST_AVAILABLE_RESULT_KEYS, result_keys);
    const int32_t characteristic_keys[] = {
        ANDROID_COLOR_CORRECTION_AVAILABLE_ABERRATION_MODES,
        ANDROID_CONTROL_AE_AVAILABLE_ANTIBANDING_MODES,
        ANDROID_CONTROL_AE_AVAILABLE_MODES,
        ANDROID_CONTROL_AE_AVAILABLE_TARGET_FPS_RANGES,
        ANDROID_CONTROL_AE_COMPENSATION_RANGE,
        ANDROID_CONTROL_AE_COMPENSATION_STEP,
        ANDROID_CONTROL_AE_LOCK_AVAILABLE,
        ANDROID_CONTROL_AF_AVAILABLE_MODES,
        ANDROID_CONTROL_AWB_AVAILABLE_MODES,
        ANDROID_CONTROL_AWB_LOCK_AVAILABLE,
        ANDROID_CONTROL_AVAILABLE_EFFECTS,
        ANDROID_CONTROL_AVAILABLE_MODES,
        ANDROID_CONTROL_AVAILABLE_SCENE_MODES,
        ANDROID_CONTROL_AVAILABLE_VIDEO_STABILIZATION_MODES,
        ANDROID_CONTROL_MAX_REGIONS,
        ANDROID_EDGE_AVAILABLE_EDGE_MODES,
        ANDROID_FLASH_INFO_AVAILABLE,
        ANDROID_INFO_SUPPORTED_HARDWARE_LEVEL,
        ANDROID_JPEG_MAX_SIZE,
        ANDROID_LENS_FACING,
        ANDROID_LENS_INFO_AVAILABLE_APERTURES,
        ANDROID_LENS_INFO_AVAILABLE_FILTER_DENSITIES,
        ANDROID_LENS_INFO_AVAILABLE_FOCAL_LENGTHS,
        ANDROID_LENS_INFO_MINIMUM_FOCUS_DISTANCE,
        ANDROID_NOISE_REDUCTION_AVAILABLE_NOISE_REDUCTION_MODES,
        ANDROID_REQUEST_AVAILABLE_CAPABILITIES,
        ANDROID_REQUEST_MAX_NUM_OUTPUT_STREAMS,
        ANDROID_REQUEST_PARTIAL_RESULT_COUNT,
        ANDROID_REQUEST_PIPELINE_DEPTH,
        ANDROID_SCALER_AVAILABLE_FORMATS,
        ANDROID_SCALER_AVAILABLE_JPEG_MIN_DURATIONS,
        ANDROID_SCALER_AVAILABLE_JPEG_SIZES,
        ANDROID_SCALER_AVAILABLE_MAX_DIGITAL_ZOOM,
        ANDROID_SCALER_AVAILABLE_MIN_FRAME_DURATIONS,
        ANDROID_SCALER_AVAILABLE_STALL_DURATIONS,
        ANDROID_SCALER_AVAILABLE_STREAM_CONFIGURATIONS,
        ANDROID_SCALER_CROPPING_TYPE,
        ANDROID_SENSOR_INFO_ACTIVE_ARRAY_SIZE,
        ANDROID_SENSOR_INFO_COLOR_FILTER_ARRANGEMENT,
        ANDROID_SENSOR_INFO_EXPOSURE_TIME_RANGE,
        ANDROID_SENSOR_INFO_MAX_FRAME_DURATION,
        ANDROID_SENSOR_INFO_PHYSICAL_SIZE,
        ANDROID_SENSOR_INFO_PIXEL_ARRAY_SIZE,
        ANDROID_SENSOR_INFO_SENSITIVITY_RANGE,
        ANDROID_SENSOR_INFO_TIMESTAMP_SOURCE,
        ANDROID_SENSOR_INFO_WHITE_LEVEL,
        ANDROID_SENSOR_MAX_ANALOG_SENSITIVITY,
        ANDROID_SENSOR_ORIENTATION,
        ANDROID_SHADING_AVAILABLE_MODES,
        ANDROID_STATISTICS_INFO_AVAILABLE_FACE_DETECT_MODES,
        ANDROID_STATISTICS_INFO_MAX_FACE_COUNT,
        ANDROID_TONEMAP_AVAILABLE_TONE_MAP_MODES,
        ANDROID_TONEMAP_MAX_CURVE_POINTS,
    };
    ok &= m.Add(ANDROID_REQUEST_AVAILABLE_CHARACTERISTICS_KEYS,
                characteristic_keys);

    if (!ok) {
        __android_log_print(ANDROID_LOG_ERROR, LOG_TAG,
                            "camera %d: static metadata construction failed", cfg.id);
        return nullptr;
    }
    return m.Release();
}

camera_metadata_t* BuildDefaultRequest() {
    MetadataBuilder m;
    bool ok = true;
    const uint8_t control_mode = ANDROID_CONTROL_MODE_AUTO;
    ok &= m.AddOne(ANDROID_CONTROL_MODE, control_mode);
    const uint8_t capture_intent = ANDROID_CONTROL_CAPTURE_INTENT_PREVIEW;
    ok &= m.AddOne(ANDROID_CONTROL_CAPTURE_INTENT, capture_intent);
    const uint8_t ae_mode = ANDROID_CONTROL_AE_MODE_ON;
    ok &= m.AddOne(ANDROID_CONTROL_AE_MODE, ae_mode);
    const uint8_t af_mode = ANDROID_CONTROL_AF_MODE_OFF;
    ok &= m.AddOne(ANDROID_CONTROL_AF_MODE, af_mode);
    const uint8_t awb_mode = ANDROID_CONTROL_AWB_MODE_AUTO;
    ok &= m.AddOne(ANDROID_CONTROL_AWB_MODE, awb_mode);
    const uint8_t ae_lock = ANDROID_CONTROL_AE_LOCK_OFF;
    ok &= m.AddOne(ANDROID_CONTROL_AE_LOCK, ae_lock);
    const uint8_t awb_lock = ANDROID_CONTROL_AWB_LOCK_OFF;
    ok &= m.AddOne(ANDROID_CONTROL_AWB_LOCK, awb_lock);
    const int32_t fps[] = {15, 30};
    ok &= m.Add(ANDROID_CONTROL_AE_TARGET_FPS_RANGE, fps);
    const uint8_t effect = ANDROID_CONTROL_EFFECT_MODE_OFF;
    ok &= m.AddOne(ANDROID_CONTROL_EFFECT_MODE, effect);
    const uint8_t scene = ANDROID_CONTROL_SCENE_MODE_DISABLED;
    ok &= m.AddOne(ANDROID_CONTROL_SCENE_MODE, scene);
    const uint8_t stabilization = ANDROID_CONTROL_VIDEO_STABILIZATION_MODE_OFF;
    ok &= m.AddOne(ANDROID_CONTROL_VIDEO_STABILIZATION_MODE, stabilization);
    const uint8_t jpeg_quality = 90;
    ok &= m.AddOne(ANDROID_JPEG_QUALITY, jpeg_quality);
    const int32_t jpeg_orientation = 0;
    ok &= m.AddOne(ANDROID_JPEG_ORIENTATION, jpeg_orientation);
    const uint8_t aberration = ANDROID_COLOR_CORRECTION_ABERRATION_MODE_OFF;
    ok &= m.AddOne(ANDROID_COLOR_CORRECTION_ABERRATION_MODE, aberration);
    const uint8_t edge = ANDROID_EDGE_MODE_OFF;
    ok &= m.AddOne(ANDROID_EDGE_MODE, edge);
    const uint8_t noise = ANDROID_NOISE_REDUCTION_MODE_OFF;
    ok &= m.AddOne(ANDROID_NOISE_REDUCTION_MODE, noise);
    const uint8_t shading = ANDROID_SHADING_MODE_OFF;
    ok &= m.AddOne(ANDROID_SHADING_MODE, shading);
    const uint8_t tonemap = ANDROID_TONEMAP_MODE_FAST;
    ok &= m.AddOne(ANDROID_TONEMAP_MODE, tonemap);
    if (!ok) {
        __android_log_print(ANDROID_LOG_ERROR, LOG_TAG,
                            "default request metadata construction failed");
        return nullptr;
    }
    return m.Release();
}

struct MediaEntity {
    uint32_t id;
    uint32_t major;
    uint32_t minor;
    uint16_t pads;
    uint16_t links;
    std::string name;
};

int OpenNodeForEntity(int media_fd, const MediaEntity& entity) {
    (void)media_fd;
    // Match the media entity's dev_t against /dev nodes with stat() instead of
    // parsing /sys/dev/char/<major>:<minor>/uevent.  That avoids a sysfs read
    // and a SELinux rule, and works for both /dev/videoN and /dev/v4l-subdevN.
    const char* prefixes[] = {"/dev/video", "/dev/v4l-subdev"};
    for (const char* prefix : prefixes) {
        for (int index = 0; index < 64; ++index) {
            char path[48];
            std::snprintf(path, sizeof(path), "%s%d", prefix, index);
            struct stat st = {};
            if (stat(path, &st) != 0 || !S_ISCHR(st.st_mode)) continue;
            if (major(st.st_rdev) != entity.major || minor(st.st_rdev) != entity.minor) {
                continue;
            }
            return open(path, O_RDWR | O_NONBLOCK | O_CLOEXEC);
        }
    }
    return -1;
}

int SetLinkEnabled(int media_fd, const MediaEntity& source, uint32_t source_pad,
                   const MediaEntity& sink, uint32_t sink_pad, bool enabled) {
    std::vector<media_pad_desc> pads(source.pads);
    std::vector<media_link_desc> links(source.links);
    media_links_enum query = {};
    query.entity = source.id;
    query.pads = pads.data();
    query.links = links.data();
    if (ioctl(media_fd, MEDIA_IOC_ENUM_LINKS, &query) < 0) return -errno;
    for (const auto& current : links) {
        if (current.source.index != source_pad ||
            current.sink.entity != sink.id || current.sink.index != sink_pad) {
            continue;
        }
        const bool is_enabled = (current.flags & MEDIA_LNK_FL_ENABLED) != 0;
        if (is_enabled == enabled) return 0;
        if ((current.flags & MEDIA_LNK_FL_IMMUTABLE) != 0) {
            return enabled ? 0 : -EPERM;
        }
        media_link_desc update = {};
        update.source = current.source;
        update.sink = current.sink;
        update.flags = enabled ? MEDIA_LNK_FL_ENABLED : 0;
        if (ioctl(media_fd, MEDIA_IOC_SETUP_LINK, &update) < 0) return -errno;
        return 0;
    }
    return -ENOENT;
}

int SetSubdevFormat(int fd, uint32_t width, uint32_t height, uint32_t code,
                    bool sink_and_source) {
    v4l2_subdev_format fmt = {};
    fmt.which = V4L2_SUBDEV_FORMAT_ACTIVE;
    fmt.format.width = width;
    fmt.format.height = height;
    fmt.format.code = code;
    fmt.format.field = V4L2_FIELD_NONE;
    const uint32_t pads = sink_and_source ? 2 : 1;
    for (uint32_t pad = 0; pad < pads; ++pad) {
        fmt.pad = pad;
        if (ioctl(fd, VIDIOC_SUBDEV_S_FMT, &fmt) < 0) return -1;
    }
    return 0;
}

int BayerCodeToFourcc(uint32_t code) {
    switch (code) {
        case MEDIA_BUS_FMT_SBGGR10_1X10: return V4L2_PIX_FMT_SBGGR10P;
        case MEDIA_BUS_FMT_SGBRG10_1X10: return V4L2_PIX_FMT_SGBRG10P;
        case MEDIA_BUS_FMT_SGRBG10_1X10: return V4L2_PIX_FMT_SGRBG10P;
        case MEDIA_BUS_FMT_SRGGB10_1X10: return V4L2_PIX_FMT_SRGGB10P;
        default: return 0;
    }
}

enum class Cfa { kBGGR, kGBRG, kGRBG, kRGGB };

Cfa FourccToCfa(uint32_t fourcc) {
    switch (fourcc) {
        case V4L2_PIX_FMT_SBGGR10P: return Cfa::kBGGR;
        case V4L2_PIX_FMT_SGBRG10P: return Cfa::kGBRG;
        case V4L2_PIX_FMT_SGRBG10P: return Cfa::kGRBG;
        case V4L2_PIX_FMT_SRGGB10P: return Cfa::kRGGB;
        default: return Cfa::kGRBG;
    }
}

// 0 = R, 1 = G, 2 = B for a CFA coordinate.
int CfaColor(Cfa cfa, int x, int y) {
    const bool odd_x = (x & 1) != 0;
    const bool odd_y = (y & 1) != 0;
    switch (cfa) {
        case Cfa::kBGGR:
            return (!odd_y) ? ((!odd_x) ? 2 : 1) : ((!odd_x) ? 1 : 0);
        case Cfa::kGBRG:
            return (!odd_y) ? ((!odd_x) ? 1 : 2) : ((!odd_x) ? 0 : 1);
        case Cfa::kGRBG:
            return (!odd_y) ? ((!odd_x) ? 1 : 0) : ((!odd_x) ? 2 : 1);
        case Cfa::kRGGB:
            return (!odd_y) ? ((!odd_x) ? 0 : 1) : ((!odd_x) ? 1 : 2);
    }
    return 1;
}

uint16_t UnpackRaw10(const uint8_t* line, int pixel) {
    const int group = pixel / 4;
    const int lane = pixel % 4;
    const uint8_t* p = line + group * 5;
    // MIPI CSI-2 RAW10 (V4L2_PIX_FMT_*10P): p[0..3] hold bits [9:2] and p[4]
    // holds the four pixels' LSB pairs [1:0] in lane order.
    const uint16_t high = static_cast<uint16_t>(p[lane]) << 2;
    const uint16_t low = static_cast<uint16_t>((p[4] >> (lane * 2)) & 0x3);
    return static_cast<uint16_t>(high | low);
}

struct RgbImage {
    int width = 0;
    int height = 0;
    std::vector<uint8_t> pixels;
};

RgbImage Demosaic(const uint8_t* raw, uint32_t stride, int width, int height,
                  uint32_t fourcc) {
    RgbImage out;
    out.width = width;
    out.height = height;
    out.pixels.resize(static_cast<size_t>(width) * height * 3);
    if (raw == nullptr || width <= 0 || height <= 0 ||
        stride < static_cast<uint32_t>((width * 10 + 7) / 8)) {
        return out;
    }

    const Cfa cfa = FourccToCfa(fourcc);
    std::vector<uint16_t> unpacked(static_cast<size_t>(width) * height);
    std::array<uint32_t, 1024> histogram = {};
    for (int y = 0; y < height; ++y) {
        const uint8_t* line = raw + static_cast<size_t>(y) * stride;
        for (int x = 0; x < width; ++x) {
            const uint16_t value = UnpackRaw10(line, x) & 0x3ff;
            unpacked[static_cast<size_t>(y) * width + x] = value;
            ++histogram[value];
        }
    }

    // Estimate a conservative black-level pedestal (1st percentile, capped at
    // 64 LSBs in 10-bit RAW10) so dark scenes are not lifted into green haze.
    const uint64_t total = static_cast<uint64_t>(width) * height;
    const uint64_t black_target = total / 100;
    const uint64_t white_target = total * 995 / 1000;
    uint64_t accumulated = 0;
    int black_level = 0;
    bool black_found = false;
    int white = 1023;
    for (int i = 0; i < 1024; ++i) {
        accumulated += histogram[i];
        if (!black_found && accumulated >= black_target) {
            black_level = std::min(i, 64);
            black_found = true;
        }
        if (accumulated >= white_target) {
            white = std::max(i, black_level + 1);
            break;
        }
    }

    // Subtract black level and accumulate per-channel sums for gray-world AWB.
    std::array<double, 3> ch_sum = {0.0, 0.0, 0.0};
    std::array<uint64_t, 3> ch_count = {0, 0, 0};
    for (int y = 0; y < height; ++y) {
        for (int x = 0; x < width; ++x) {
            const size_t idx = static_cast<size_t>(y) * width + x;
            const int v = std::max(0, static_cast<int>(unpacked[idx]) - black_level);
            unpacked[idx] = static_cast<uint16_t>(v);
            const int c = CfaColor(cfa, x, y);
            ch_sum[c] += v;
            ++ch_count[c];
        }
    }
    const double r_mean = ch_count[0] ? ch_sum[0] / ch_count[0] : 1.0;
    const double g_mean = ch_count[1] ? ch_sum[1] / ch_count[1] : 1.0;
    const double b_mean = ch_count[2] ? ch_sum[2] / ch_count[2] : 1.0;
    const float wb_r = r_mean > 1.0 ? std::clamp(static_cast<float>(g_mean / r_mean), 0.5f, 3.0f) : 1.0f;
    const float wb_g = 1.0f;
    const float wb_b = b_mean > 1.0 ? std::clamp(static_cast<float>(g_mean / b_mean), 0.5f, 3.0f) : 1.0f;
    const std::array<float, 3> wb_gain = {wb_r, wb_g, wb_b};

    // Provisional per-frame linear normalization (not a closed-loop AE).
    const float effective_white = static_cast<float>(std::max(white - black_level, 1));
    const float norm_gain = std::min(16.0f, 1.0f / (effective_white / 1023.0f));
    static const std::array<uint8_t, 1024> kGammaLut = [] {
        std::array<uint8_t, 1024> lut = {};
        for (int i = 0; i < 1024; ++i) {
            const float lin = static_cast<float>(i) / 1023.0f;
            const float srgb = lin <= 0.0031308f
                                   ? 12.92f * lin
                                   : 1.055f * std::pow(lin, 1.0f / 2.4f) - 0.055f;
            lut[i] = static_cast<uint8_t>(std::clamp(srgb * 255.0f + 0.5f, 0.0f, 255.0f));
        }
        return lut;
    }();

    for (int y = 0; y < height; ++y) {
        for (int x = 0; x < width; ++x) {
            const int center_color = CfaColor(cfa, x, y);
            const size_t dst = (static_cast<size_t>(y) * width + x) * 3;
            for (int channel = 0; channel < 3; ++channel) {
                uint32_t sum = 0;
                uint32_t count = 0;
                if (center_color == channel) {
                    sum = unpacked[static_cast<size_t>(y) * width + x];
                    count = 1;
                } else {
                    for (int dy = -1; dy <= 1; ++dy) {
                        const int sy = y + dy;
                        if (sy < 0 || sy >= height) continue;
                        for (int dx = -1; dx <= 1; ++dx) {
                            const int sx = x + dx;
                            if (sx < 0 || sx >= width) continue;
                            if (CfaColor(cfa, sx, sy) != channel) continue;
                            sum += unpacked[static_cast<size_t>(sy) * width + sx];
                            ++count;
                        }
                    }
                }
                if (count == 0) {
                    sum = unpacked[static_cast<size_t>(y) * width + x];
                    count = 1;
                }
                const float linear = (static_cast<float>(sum) / static_cast<float>(count)) *
                                     norm_gain * wb_gain[channel];
                const int lut_idx = std::clamp(static_cast<int>(linear + 0.5f), 0, 1023);
                out.pixels[dst + channel] = kGammaLut[lut_idx];
            }
        }
    }
    return out;
}

void SampleRgb(const RgbImage& src, int dst_width, int dst_height,
               std::vector<uint8_t>* dst) {
    dst->resize(static_cast<size_t>(dst_width) * dst_height * 3);
    if (src.width <= 0 || src.height <= 0 || dst_width <= 0 || dst_height <= 0) {
        std::fill(dst->begin(), dst->end(), 0);
        return;
    }
    // Use std::max (cover / center-crop) to match
    // ANDROID_SCALER_CROPPING_TYPE_CENTER_ONLY.  Using std::min caused
    // negative crop offsets that clamped to row 0 / height-1 and produced
    // repeated edge bars when mapping 16:9 rear frames into 4:3 streams.
    const float scale_x = static_cast<float>(dst_width) / src.width;
    const float scale_y = static_cast<float>(dst_height) / src.height;
    const float scale = std::max(scale_x, scale_y);
    const float crop_w = static_cast<float>(dst_width) / scale;
    const float crop_h = static_cast<float>(dst_height) / scale;
    const float crop_x = (static_cast<float>(src.width) - crop_w) * 0.5f;
    const float crop_y = (static_cast<float>(src.height) - crop_h) * 0.5f;
    for (int y = 0; y < dst_height; ++y) {
        const float fy = std::clamp(
            crop_y + (static_cast<float>(y) + 0.5f) / scale - 0.5f,
            0.0f, static_cast<float>(src.height - 1));
        const int y0 = static_cast<int>(fy);
        const int y1 = std::min(y0 + 1, src.height - 1);
        const float wy = fy - static_cast<float>(y0);
        for (int x = 0; x < dst_width; ++x) {
            const float fx = std::clamp(
                crop_x + (static_cast<float>(x) + 0.5f) / scale - 0.5f,
                0.0f, static_cast<float>(src.width - 1));
            const int x0 = static_cast<int>(fx);
            const int x1 = std::min(x0 + 1, src.width - 1);
            const float wx = fx - static_cast<float>(x0);
            const size_t s00 = (static_cast<size_t>(y0) * src.width + x0) * 3;
            const size_t s01 = (static_cast<size_t>(y0) * src.width + x1) * 3;
            const size_t s10 = (static_cast<size_t>(y1) * src.width + x0) * 3;
            const size_t s11 = (static_cast<size_t>(y1) * src.width + x1) * 3;
            const size_t d = (static_cast<size_t>(y) * dst_width + x) * 3;
            for (int c = 0; c < 3; ++c) {
                const float top = src.pixels[s00 + c] * (1.0f - wx) +
                                  src.pixels[s01 + c] * wx;
                const float bot = src.pixels[s10 + c] * (1.0f - wx) +
                                  src.pixels[s11 + c] * wx;
                (*dst)[d + c] = static_cast<uint8_t>(
                    std::clamp(top * (1.0f - wy) + bot * wy + 0.5f, 0.0f, 255.0f));
            }
        }
    }
}

void RgbToYuv(const std::vector<uint8_t>& rgb, int width, int height,
              std::vector<uint8_t>* y_plane, std::vector<uint8_t>* cb_plane,
              std::vector<uint8_t>* cr_plane) {
    y_plane->resize(static_cast<size_t>(width) * height);
    cb_plane->resize(static_cast<size_t>((width + 1) / 2) * ((height + 1) / 2));
    cr_plane->resize(cb_plane->size());
    std::vector<int> cb_full(static_cast<size_t>(width) * height);
    std::vector<int> cr_full(static_cast<size_t>(width) * height);
    for (int y = 0; y < height; ++y) {
        for (int x = 0; x < width; ++x) {
            const size_t i = (static_cast<size_t>(y) * width + x) * 3;
            const int r = rgb[i];
            const int g = rgb[i + 1];
            const int b = rgb[i + 2];
            const int yy = std::clamp((77 * r + 150 * g + 29 * b) >> 8, 0, 255);
            const int cb = std::clamp(128 + ((-43 * r - 85 * g + 128 * b) >> 8),
                                      0, 255);
            const int cr = std::clamp(128 + ((128 * r - 107 * g - 21 * b) >> 8),
                                      0, 255);
            (*y_plane)[static_cast<size_t>(y) * width + x] = yy;
            cb_full[static_cast<size_t>(y) * width + x] = cb;
            cr_full[static_cast<size_t>(y) * width + x] = cr;
        }
    }
    const int cw = (width + 1) / 2;
    const int ch = (height + 1) / 2;
    for (int y = 0; y < ch; ++y) {
        for (int x = 0; x < cw; ++x) {
            int cb_sum = 0;
            int cr_sum = 0;
            int count = 0;
            for (int dy = 0; dy < 2; ++dy) {
                const int sy = y * 2 + dy;
                if (sy >= height) continue;
                for (int dx = 0; dx < 2; ++dx) {
                    const int sx = x * 2 + dx;
                    if (sx >= width) continue;
                    cb_sum += cb_full[static_cast<size_t>(sy) * width + sx];
                    cr_sum += cr_full[static_cast<size_t>(sy) * width + sx];
                    ++count;
                }
            }
            (*cb_plane)[static_cast<size_t>(y) * cw + x] =
                static_cast<uint8_t>(cb_sum / count);
            (*cr_plane)[static_cast<size_t>(y) * cw + x] =
                static_cast<uint8_t>(cr_sum / count);
        }
    }
}

bool EncodeJpeg(const std::vector<uint8_t>& rgb, int width, int height, int quality,
                std::vector<uint8_t>* output) {
    jpeg_compress_struct cinfo = {};
    jpeg_error_mgr error = {};
    cinfo.err = jpeg_std_error(&error);
    jpeg_create_compress(&cinfo);
    unsigned char* buffer = nullptr;
    unsigned long size = 0;
    jpeg_mem_dest(&cinfo, &buffer, &size);
    cinfo.image_width = width;
    cinfo.image_height = height;
    cinfo.input_components = 3;
    cinfo.in_color_space = JCS_RGB;
    jpeg_set_defaults(&cinfo);
    jpeg_set_quality(&cinfo, std::clamp(quality, 50, 100), TRUE);
    jpeg_start_compress(&cinfo, TRUE);
    while (cinfo.next_scanline < cinfo.image_height) {
        JSAMPROW row = const_cast<JSAMPROW>(
            rgb.data() + static_cast<size_t>(cinfo.next_scanline) * width * 3);
        jpeg_write_scanlines(&cinfo, &row, 1);
    }
    jpeg_finish_compress(&cinfo);
    output->assign(buffer, buffer + size);
    jpeg_destroy_compress(&cinfo);
    std::free(buffer);
    return !output->empty();
}

// Mirrors Camera3Device::getJpegBufferSize() in
// frameworks/av/services/camera/libcameraservice/device3/Camera3Device.cpp.
// BLOB gralloc buffers are allocated with width == this size and height == 1,
// so the AIDL CameraBlob footer must be written to the very end of this size.
int64_t ComputeJpegBufferSize(int width, int height, int max_width, int max_height) {
    const float scale = static_cast<float>(static_cast<int64_t>(width) * height) /
                        static_cast<float>(static_cast<int64_t>(max_width) * max_height);
    const int64_t min_size = kMinJpegBufferSize;
    const int64_t max_size = kMaxJpegBufferSize;
    return static_cast<int64_t>(scale * (max_size - min_size) + min_size);
}

class RawCapture {
  public:
    explicit RawCapture(const CameraConfig& cfg) : cfg_(cfg) {}
    ~RawCapture() { Stop(); }

    int Start() {
        std::lock_guard<std::mutex> lock(mu_);
        if (started_) return 0;
        int r = OpenMediaAndNodes();
        if (r == 0) r = ConfigureFormats();
        if (r == 0) r = StartBuffers();
        if (r < 0) {
            __android_log_print(ANDROID_LOG_ERROR, LOG_TAG,
                                "camera %d: RAW pipeline start step failed r=%d errno=%d (%s)",
                                cfg_.id, r, errno, std::strerror(errno));
            CleanupLocked();
            return -ENODEV;
        }
        started_ = true;
        __android_log_print(ANDROID_LOG_INFO, LOG_TAG,
                            "camera %d: RAW pipeline started %ux%u fourcc=%#x",
                            cfg_.id, source_width_, source_height_, fourcc_);
        return 0;
    }

    void Stop() {
        std::lock_guard<std::mutex> lock(mu_);
        CleanupLocked();
    }

    uint32_t source_width() const { return source_width_; }
    uint32_t source_height() const { return source_height_; }
    uint32_t fourcc() const { return fourcc_; }

    int Capture(std::vector<uint8_t>* raw, uint32_t* stride) {
        std::lock_guard<std::mutex> lock(mu_);
        if (!started_) return -ENODEV;
        pollfd pfd = {video_fd_, POLLIN, 0};
        const int poll_result = poll(&pfd, 1, kCaptureTimeoutMs);
        if (poll_result <= 0) return poll_result == 0 ? -ETIMEDOUT : -errno;
        if (pfd.revents & (POLLERR | POLLHUP | POLLNVAL)) {
            __android_log_print(ANDROID_LOG_ERROR, LOG_TAG,
                                "camera %d: RAW poll error revents=%#x",
                                cfg_.id, pfd.revents);
            if (pfd.revents & POLLNVAL) return -EBADF;
        }
        v4l2_plane plane = {};
        v4l2_buffer buffer = {};
        buffer.type = V4L2_BUF_TYPE_VIDEO_CAPTURE_MPLANE;
        buffer.memory = V4L2_MEMORY_MMAP;
        buffer.length = 1;
        buffer.m.planes = &plane;
        if (ioctl(video_fd_, VIDIOC_DQBUF, &buffer) < 0) {
            const int e = errno;
            __android_log_print(ANDROID_LOG_ERROR, LOG_TAG,
                                "camera %d: RAW DQBUF failed errno=%d (%s)",
                                cfg_.id, e, std::strerror(e));
            return -e;
        }
        if (buffer.index >= buffers_.size() || plane.bytesused == 0) {
            (void)ioctl(video_fd_, VIDIOC_QBUF, &buffer);
            return -EIO;
        }
        const auto& mapped = buffers_[buffer.index];
        const auto* bytes = static_cast<const uint8_t*>(mapped.data);
        const uint32_t used = std::min<uint32_t>(
            plane.bytesused, static_cast<uint32_t>(mapped.length));
        raw->assign(bytes, bytes + used);
        *stride = format_.fmt.pix_mp.plane_fmt[0].bytesperline;
        if (ioctl(video_fd_, VIDIOC_QBUF, &buffer) < 0) {
            const int e = errno;
            __android_log_print(ANDROID_LOG_ERROR, LOG_TAG,
                                "camera %d: RAW requeue failed errno=%d (%s)",
                                cfg_.id, e, std::strerror(e));
            return -e;
        }
        return 0;
    }

  private:
    struct MappedBuffer {
        void* data = nullptr;
        size_t length = 0;
    };

    int OpenMediaAndNodes() {
        std::vector<MediaEntity> entities;
        for (int index = 0; index < 4; ++index) {
            char path[32];
            std::snprintf(path, sizeof(path), "/dev/media%d", index);
            int fd = open(path, O_RDWR | O_CLOEXEC);
            if (fd < 0) continue;
            entities.clear();
            media_entity_desc desc = {};
            desc.id = MEDIA_ENT_ID_FLAG_NEXT;
            while (ioctl(fd, MEDIA_IOC_ENUM_ENTITIES, &desc) == 0) {
                MediaEntity entity;
                entity.id = desc.id & ~MEDIA_ENT_ID_FLAG_NEXT;
                entity.major = desc.dev.major;
                entity.minor = desc.dev.minor;
                entity.pads = desc.pads;
                entity.links = desc.links;
                entity.name = desc.name;
                entities.push_back(entity);
                desc.id |= MEDIA_ENT_ID_FLAG_NEXT;
            }
            auto find = [&](const char* name) -> const MediaEntity* {
                for (const auto& entity : entities) {
                    if (entity.name == name) return &entity;
                }
                return nullptr;
            };
            const MediaEntity* sensor = find(cfg_.sensor);
            const MediaEntity* csiphy = find(cfg_.csiphy);
            const MediaEntity* csid = find(cfg_.csid);
            const MediaEntity* rdi = find(cfg_.rdi);
            const MediaEntity* video = find(cfg_.video);
            if (sensor && csiphy && csid && rdi && video) {
                sensor_ = *sensor;
                csiphy_ = *csiphy;
                csid_ = *csid;
                rdi_ = *rdi;
                video_ = *video;
                entities_found_ = true;
                media_fd_ = fd;
                break;
            }
            close(fd);
        }
        auto find = [&](const char* name) -> const MediaEntity* {
            for (const auto& entity : entities) {
                if (entity.name == name) return &entity;
            }
            return nullptr;
        };
        if (media_fd_ < 0) {
            __android_log_print(ANDROID_LOG_ERROR, LOG_TAG,
                                "camera %d: media graph entities not found", cfg_.id);
            return -ENODEV;
        }
        if (!entities_found_) {
            __android_log_print(ANDROID_LOG_ERROR, LOG_TAG,
                                "camera %d: media path incomplete", cfg_.id);
            return -ENODEV;
        }
        // Only the two links between CSIPHY/CSID/VFE RDI are mutable.  The
        // sensor->CSIPHY and RDI->video links are immutable and already enabled.
        // Disable the known dynamic links for both supported paths first so a
        // rear/front switch cannot leave two CSIDs connected to one RDI.
        for (const auto& other : kConfigs) {
            if (other.id == cfg_.id) continue;
            const MediaEntity* other_csiphy = find(other.csiphy);
            const MediaEntity* other_csid = find(other.csid);
            const MediaEntity* other_rdi = find(other.rdi);
            if (other_csiphy == nullptr || other_csid == nullptr ||
                other_rdi == nullptr) {
                return -ENODEV;
            }
            const int r1 = SetLinkEnabled(media_fd_, *other_csiphy, 1, *other_csid, 0, false);
            const int r2 = (r1 < 0) ? r1 : SetLinkEnabled(media_fd_, *other_csid, 1, *other_rdi, 0, false);
            if (r2 < 0) {
                __android_log_print(ANDROID_LOG_ERROR, LOG_TAG,
                                    "camera %d: could not quiesce media links: %s",
                                    cfg_.id, std::strerror(-r2));
                return r2;
            }
        }
        const int r1 = SetLinkEnabled(media_fd_, csiphy_, 1, csid_, 0, true);
        const int r2 = (r1 < 0) ? r1 : SetLinkEnabled(media_fd_, csid_, 1, rdi_, 0, true);
        if (r2 < 0) {
            __android_log_print(ANDROID_LOG_ERROR, LOG_TAG,
                                "camera %d: media link setup failed: %s", cfg_.id,
                                std::strerror(-r2));
            return r2;
        }
        sensor_fd_ = OpenNodeForEntity(media_fd_, sensor_);
        csiphy_fd_ = OpenNodeForEntity(media_fd_, csiphy_);
        csid_fd_ = OpenNodeForEntity(media_fd_, csid_);
        rdi_fd_ = OpenNodeForEntity(media_fd_, rdi_);
        video_fd_ = OpenNodeForEntity(media_fd_, video_);
        if (sensor_fd_ < 0 || csiphy_fd_ < 0 || csid_fd_ < 0 || rdi_fd_ < 0 ||
            video_fd_ < 0) {
            __android_log_print(ANDROID_LOG_ERROR, LOG_TAG,
                                "camera %d: V4L2 node open failed", cfg_.id);
            return -ENODEV;
        }
        return 0;
    }

    int ConfigureFormats() {
        v4l2_subdev_format sensor_format = {};
        sensor_format.which = V4L2_SUBDEV_FORMAT_ACTIVE;
        sensor_format.pad = 0;
        sensor_format.format.width = cfg_.source_width;
        sensor_format.format.height = cfg_.source_height;
        sensor_format.format.code = MEDIA_BUS_FMT_SGRBG10_1X10;
        sensor_format.format.field = V4L2_FIELD_NONE;
        if (ioctl(sensor_fd_, VIDIOC_SUBDEV_S_FMT, &sensor_format) < 0) {
            __android_log_print(ANDROID_LOG_ERROR, LOG_TAG,
                                "camera %d: sensor S_FMT failed errno=%d (%s)",
                                cfg_.id, errno, std::strerror(errno));
            return -1;
        }
        if (ioctl(sensor_fd_, VIDIOC_SUBDEV_G_FMT, &sensor_format) < 0) {
            __android_log_print(ANDROID_LOG_ERROR, LOG_TAG,
                                "camera %d: sensor G_FMT failed errno=%d (%s)",
                                cfg_.id, errno, std::strerror(errno));
            return -1;
        }
        const uint32_t width = sensor_format.format.width;
        const uint32_t height = sensor_format.format.height;
        const uint32_t code = sensor_format.format.code;
        if (SetSubdevFormat(csiphy_fd_, width, height, code, true) < 0 ||
            SetSubdevFormat(csid_fd_, width, height, code, true) < 0 ||
            SetSubdevFormat(rdi_fd_, width, height, code, true) < 0) {
            __android_log_print(ANDROID_LOG_ERROR, LOG_TAG,
                                "camera %d: csiphy/csid/rdi S_FMT failed errno=%d (%s)",
                                cfg_.id, errno, std::strerror(errno));
            return -1;
        }
        v4l2_subdev_format rdi_format = {};
        rdi_format.which = V4L2_SUBDEV_FORMAT_ACTIVE;
        rdi_format.pad = 1;
        if (ioctl(rdi_fd_, VIDIOC_SUBDEV_G_FMT, &rdi_format) < 0) {
            __android_log_print(ANDROID_LOG_ERROR, LOG_TAG,
                                "camera %d: rdi G_FMT failed errno=%d (%s)",
                                cfg_.id, errno, std::strerror(errno));
            return -1;
        }
        const int fourcc = BayerCodeToFourcc(rdi_format.format.code);
        if (fourcc == 0) {
            __android_log_print(ANDROID_LOG_ERROR, LOG_TAG,
                                "camera %d: unsupported RDI code %#x",
                                cfg_.id, rdi_format.format.code);
            return -1;
        }
        fourcc_ = static_cast<uint32_t>(fourcc);
        format_ = {};
        format_.type = V4L2_BUF_TYPE_VIDEO_CAPTURE_MPLANE;
        format_.fmt.pix_mp.width = width;
        format_.fmt.pix_mp.height = height;
        format_.fmt.pix_mp.pixelformat = fourcc_;
        format_.fmt.pix_mp.field = V4L2_FIELD_NONE;
        if (ioctl(video_fd_, VIDIOC_S_FMT, &format_) < 0) {
            __android_log_print(ANDROID_LOG_ERROR, LOG_TAG,
                                "camera %d: video S_FMT failed errno=%d (%s)",
                                cfg_.id, errno, std::strerror(errno));
            return -1;
        }
        if (ioctl(video_fd_, VIDIOC_G_FMT, &format_) < 0) {
            __android_log_print(ANDROID_LOG_ERROR, LOG_TAG,
                                "camera %d: video G_FMT failed errno=%d (%s)",
                                cfg_.id, errno, std::strerror(errno));
            return -1;
        }
        source_width_ = format_.fmt.pix_mp.width;
        source_height_ = format_.fmt.pix_mp.height;
        return 0;
    }

    int StartBuffers() {
        v4l2_requestbuffers request = {};
        request.count = kRawBufferCount;
        request.type = V4L2_BUF_TYPE_VIDEO_CAPTURE_MPLANE;
        request.memory = V4L2_MEMORY_MMAP;
        if (ioctl(video_fd_, VIDIOC_REQBUFS, &request) < 0) {
            __android_log_print(ANDROID_LOG_ERROR, LOG_TAG,
                                "camera %d: REQBUFS failed errno=%d (%s)",
                                cfg_.id, errno, std::strerror(errno));
            return -1;
        }
        buffers_.resize(request.count);
        for (uint32_t i = 0; i < request.count; ++i) {
            v4l2_plane plane = {};
            v4l2_buffer buffer = {};
            buffer.type = request.type;
            buffer.memory = request.memory;
            buffer.index = i;
            buffer.length = 1;
            buffer.m.planes = &plane;
            if (ioctl(video_fd_, VIDIOC_QUERYBUF, &buffer) < 0) {
                __android_log_print(ANDROID_LOG_ERROR, LOG_TAG,
                                    "camera %d: QUERYBUF failed errno=%d (%s)",
                                    cfg_.id, errno, std::strerror(errno));
                return -1;
            }
            void* mapped = mmap(nullptr, plane.length, PROT_READ | PROT_WRITE,
                                MAP_SHARED, video_fd_, plane.m.mem_offset);
            if (mapped == MAP_FAILED) {
                __android_log_print(ANDROID_LOG_ERROR, LOG_TAG,
                                    "camera %d: mmap failed errno=%d (%s)",
                                    cfg_.id, errno, std::strerror(errno));
                return -1;
            }
            buffers_[i] = {mapped, plane.length};
            if (ioctl(video_fd_, VIDIOC_QBUF, &buffer) < 0) {
                __android_log_print(ANDROID_LOG_ERROR, LOG_TAG,
                                    "camera %d: initial QBUF failed errno=%d (%s)",
                                    cfg_.id, errno, std::strerror(errno));
                return -1;
            }
        }
        v4l2_buf_type type = V4L2_BUF_TYPE_VIDEO_CAPTURE_MPLANE;
        if (ioctl(video_fd_, VIDIOC_STREAMON, &type) < 0) {
            __android_log_print(ANDROID_LOG_ERROR, LOG_TAG,
                                "camera %d: STREAMON failed errno=%d (%s)",
                                cfg_.id, errno, std::strerror(errno));
            return -1;
        }
        streaming_ = true;
        return 0;
    }

    void CleanupLocked() {
        if (streaming_ && video_fd_ >= 0) {
            v4l2_buf_type type = V4L2_BUF_TYPE_VIDEO_CAPTURE_MPLANE;
            (void)ioctl(video_fd_, VIDIOC_STREAMOFF, &type);
            streaming_ = false;
        }
        for (auto& buffer : buffers_) {
            if (buffer.data != nullptr) munmap(buffer.data, buffer.length);
        }
        buffers_.clear();
        if (video_fd_ >= 0) {
            v4l2_requestbuffers request = {};
            request.count = 0;
            request.type = V4L2_BUF_TYPE_VIDEO_CAPTURE_MPLANE;
            request.memory = V4L2_MEMORY_MMAP;
            (void)ioctl(video_fd_, VIDIOC_REQBUFS, &request);
        }
        for (int* fd : {&video_fd_, &rdi_fd_, &csid_fd_, &csiphy_fd_, &sensor_fd_,
                        &media_fd_}) {
            if (*fd >= 0) close(*fd);
            *fd = -1;
        }
        started_ = false;
        entities_found_ = false;
    }

    const CameraConfig& cfg_;
    std::mutex mu_;
    bool started_ = false;
    bool streaming_ = false;
    int media_fd_ = -1;
    int sensor_fd_ = -1;
    int csiphy_fd_ = -1;
    int csid_fd_ = -1;
    int rdi_fd_ = -1;
    int video_fd_ = -1;
    MediaEntity sensor_ = {};
    MediaEntity csiphy_ = {};
    MediaEntity csid_ = {};
    MediaEntity rdi_ = {};
    MediaEntity video_ = {};
    bool entities_found_ = false;
    uint32_t fourcc_ = 0;
    uint32_t source_width_ = 0;
    uint32_t source_height_ = 0;
    v4l2_format format_ = {};
    std::vector<MappedBuffer> buffers_;
};

class LockedGrallocBuffer {
  public:
    LockedGrallocBuffer() = default;
    ~LockedGrallocBuffer() { Unlock(); }

    int Lock(gralloc_module_t* module, camera3_stream_buffer_t* buffer,
             bool yuv) {
        if (module == nullptr || buffer == nullptr || buffer->buffer == nullptr ||
            *buffer->buffer == nullptr) {
            return -EINVAL;
        }
        const buffer_handle_t handle = *buffer->buffer;
        if (buffer->acquire_fence >= 0) {
            const int wait_result = sync_wait(buffer->acquire_fence, kFenceTimeoutMs);
            close(buffer->acquire_fence);
            buffer->acquire_fence = -1;
            if (wait_result < 0) return -ETIMEDOUT;
        }
        if (yuv) {
            if (module->lock_ycbcr == nullptr) return -ENOSYS;
            const int result = module->lock_ycbcr(
                module, handle, buffer->stream->usage, 0, 0,
                buffer->stream->width, buffer->stream->height, &ycbcr_);
            if (result != 0) return result;
        } else {
            void* address = nullptr;
            // BLOB gralloc buffers are size-only allocations: the actual
            // allocation dimensions are (JPEG buffer size, 1), not the image
            // width/height carried by camera3_stream_t.  An all-zero access
            // region is the public gralloc/IMapper spelling for "whole buffer".
            const int result = module->lock(
                module, handle, buffer->stream->usage, 0, 0, 0, 0, &address);
            if (result != 0) return result;
            address_ = static_cast<uint8_t*>(address);
        }
        module_ = module;
        handle_ = handle;
        yuv_ = yuv;
        locked_ = true;
        return 0;
    }

    void Unlock() {
        if (locked_ && module_ != nullptr && module_->unlock != nullptr) {
            module_->unlock(module_, handle_);
        }
        module_ = nullptr;
        handle_ = nullptr;
        locked_ = false;
        yuv_ = false;
        address_ = nullptr;
    }

    const android_ycbcr& Ycbcr() const { return ycbcr_; }
    uint8_t* Address() const { return address_; }

  private:
    gralloc_module_t* module_ = nullptr;
    buffer_handle_t handle_ = nullptr;
    bool locked_ = false;
    bool yuv_ = false;
    android_ycbcr ycbcr_ = {};
    uint8_t* address_ = nullptr;
};

class NabuCameraDevice {
    struct WorkRequest {
        uint32_t frame_number = 0;
        std::vector<camera3_stream_buffer_t> outputs;
        int jpeg_quality = 90;
        bool reject = false;
        uint64_t generation = 0;
    };

  public:
    explicit NabuCameraDevice(const CameraConfig& config)
        : config_(config), raw_capture_(config) {
        std::memset(&device_, 0, sizeof(device_));
        device_.common.tag = HARDWARE_DEVICE_TAG;
        device_.common.version = CAMERA_DEVICE_API_VERSION_3_4;
        device_.common.close = CloseDevice;
        device_.common.module = nullptr;
        device_.ops = const_cast<camera3_device_ops_t*>(&kOps);
        device_.priv = this;
        template_ = BuildDefaultRequest();
        worker_ = std::thread([this] { WorkerLoop(); });
    }

    ~NabuCameraDevice() {
        std::deque<WorkRequest> pending;
        {
            std::lock_guard<std::mutex> lock(queue_mutex_);
            stop_worker_ = true;
            pending.swap(queue_);
        }
        queue_cv_.notify_all();
        if (worker_.joinable()) worker_.join();
        for (auto& work : pending) {
            if (callbacks_ != nullptr) {
                ReturnResult(work.frame_number, work.outputs, nullptr, true);
            }
        }
        raw_capture_.Stop();
        if (template_ != nullptr) free_camera_metadata(template_);
    }

    int Open(const hw_module_t* module, hw_device_t** out) {
        const hw_module_t* gralloc_module = nullptr;
        if (hw_get_module(GRALLOC_HARDWARE_MODULE_ID, &gralloc_module) < 0 ||
            gralloc_module == nullptr) {
            __android_log_print(ANDROID_LOG_ERROR, LOG_TAG,
                                "camera %d: legacy gralloc module unavailable", config_.id);
            return -ENODEV;
        }
        gralloc_ = const_cast<gralloc_module_t*>(
            reinterpret_cast<const gralloc_module_t*>(gralloc_module));
        device_.common.module = const_cast<hw_module_t*>(module);
        *out = &device_.common;
        return 0;
    }

    camera3_device_t* device() { return &device_; }

  private:
    static int CloseDevice(hw_device_t* device) {
        auto* camera = reinterpret_cast<NabuCameraDevice*>(
            reinterpret_cast<camera3_device_t*>(device)->priv);
        delete camera;
        return 0;
    }

    static int Initialize(const camera3_device_t* device,
                          const camera3_callback_ops_t* callbacks) {
        auto* self = From(device);
        if (callbacks == nullptr) return -EINVAL;
        std::lock_guard<std::mutex> lock(self->mutex_);
        self->callbacks_ = callbacks;
        return 0;
    }

    static int ConfigureStreams(const camera3_device_t* device,
                                camera3_stream_configuration_t* config) {
        auto* self = From(device);
        if (config == nullptr || config->num_streams == 0 ||
            config->num_streams > kMaxOutputs || config->streams == nullptr) {
            return -EINVAL;
        }
        std::lock_guard<std::mutex> lock(self->mutex_);
        for (uint32_t i = 0; i < config->num_streams; ++i) {
            camera3_stream_t* stream = config->streams[i];
            if (stream == nullptr || stream->stream_type != CAMERA3_STREAM_OUTPUT ||
                stream->width == 0 || stream->height == 0 ||
                (stream->width & 1) != 0 || (stream->height & 1) != 0 ||
                stream->width > static_cast<uint32_t>(self->config_.pixel_array_width) ||
                stream->height > static_cast<uint32_t>(self->config_.pixel_array_height)) {
                return -EINVAL;
            }
            const bool yuv = stream->format == HAL_PIXEL_FORMAT_YCbCr_420_888 ||
                             stream->format == HAL_PIXEL_FORMAT_IMPLEMENTATION_DEFINED;
            if (!yuv && stream->format != HAL_PIXEL_FORMAT_BLOB) return -EINVAL;
            stream->max_buffers = kRawBufferCount;
            // The Lineage AIDL provider maps legacy camera3_stream_t.usage to
            // HalStream.producerUsage (the framework value sent in is only the
            // consumer endpoint usage).  minigbm resolves
            // IMPLEMENTATION_DEFINED to NV12 only when HW_CAMERA_WRITE is set,
            // and gralloc0 lock()/lock_ycbcr() reject a buffer without any
            // SW_READ/SW_WRITE usage bit.  This HAL writes both YUV and BLOB
            // buffers from the CPU.
            stream->usage = GRALLOC_USAGE_HW_CAMERA_WRITE | GRALLOC_USAGE_SW_WRITE_OFTEN;
        }
        // Invalidate any request already popped by the worker and prevent
        // Capture() until the new pipeline has been started successfully.
        self->configured_ = false;
        self->generation_.fetch_add(1, std::memory_order_acq_rel);
        self->raw_capture_.Stop();
        self->streams_.clear();
        for (uint32_t i = 0; i < config->num_streams; ++i) {
            self->streams_.push_back(config->streams[i]);
        }
        int start_result = self->raw_capture_.Start();
        if (start_result < 0) {
            // S59 raw logs show the first STREAMON after a fresh path/link
            // setup can fail with -EPIPE (link_validate) and succeed after
            // reopening the graph once.  Retry once without toggling the
            // selected links.
            __android_log_print(ANDROID_LOG_WARN, LOG_TAG,
                                "camera %d: RAW pipeline start failed (%d), retrying",
                                self->config_.id, start_result);
            self->raw_capture_.Stop();
            usleep(50000);
            start_result = self->raw_capture_.Start();
        }
        if (start_result == 0) self->configured_ = true;
        return start_result;
    }

    static const camera_metadata_t* ConstructDefaultRequest(
        const camera3_device_t* device, int type) {
        auto* self = From(device);
        if (type < CAMERA3_TEMPLATE_PREVIEW || type >= CAMERA3_TEMPLATE_COUNT) {
            return nullptr;
        }
        return self->template_;
    }

    static int ProcessCaptureRequest(const camera3_device_t* device,
                                     camera3_capture_request_t* request) {
        auto* self = From(device);
        if (request == nullptr || request->num_output_buffers == 0 ||
            request->num_output_buffers > kMaxOutputs ||
            request->output_buffers == nullptr) {
            return -EINVAL;
        }
        WorkRequest work;
        work.frame_number = request->frame_number;
        work.outputs.assign(request->output_buffers,
                            request->output_buffers + request->num_output_buffers);
        if (request->settings != nullptr) {
            camera_metadata_ro_entry entry = {};
            if (find_camera_metadata_ro_entry(request->settings, ANDROID_JPEG_QUALITY,
                                              &entry) == 0 &&
                entry.count > 0) {
                work.jpeg_quality = entry.data.u8[0];
            }
        }
        {
            std::lock_guard<std::mutex> lock(self->queue_mutex_);
            if (self->stop_worker_) return -ENODEV;
            work.reject = self->flushing_;
            work.generation = self->generation_.load(std::memory_order_acquire);
            self->queue_.push_back(std::move(work));
        }
        self->queue_cv_.notify_one();
        return 0;
    }

    void ProcessWork(WorkRequest& work) {
        std::lock_guard<std::mutex> lock(mutex_);
        auto& outputs = work.outputs;
        for (auto& output : outputs) output.status = CAMERA3_BUFFER_STATUS_ERROR;
        if (callbacks_ == nullptr) return;
        const uint64_t current_generation =
            generation_.load(std::memory_order_acquire);
        if (work.reject || work.generation != current_generation ||
            !configured_ || streams_.empty()) {
            // Stale request popped by the worker before flush/configure.
            ReturnResult(work.frame_number, outputs, nullptr, true);
            return;
        }

        std::vector<uint8_t> packed;
        uint32_t stride = 0;
        int result = raw_capture_.Capture(&packed, &stride);
        if (result < 0) {
            __android_log_print(ANDROID_LOG_ERROR, LOG_TAG,
                                "camera %d: RAW capture failed: %s", config_.id,
                                std::strerror(-result));
            ReturnResult(work.frame_number, outputs, nullptr, true);
            return;
        }

        const int source_width = raw_capture_.source_width();
        const int source_height = raw_capture_.source_height();
        RgbImage source = Demosaic(packed.data(), stride, source_width, source_height,
                                   raw_capture_.fourcc());
        bool all_ok = source.pixels.size() ==
                      static_cast<size_t>(source_width) * source_height * 3;

        for (auto& output : outputs) {
            if (!all_ok) break;
            const bool is_yuv =
                output.stream->format == HAL_PIXEL_FORMAT_YCbCr_420_888 ||
                output.stream->format == HAL_PIXEL_FORMAT_IMPLEMENTATION_DEFINED;
            LockedGrallocBuffer locked;
            if (locked.Lock(gralloc_, &output, is_yuv) != 0) {
                all_ok = false;
                break;
            }
            std::vector<uint8_t> scaled;
            SampleRgb(source, output.stream->width, output.stream->height, &scaled);
            if (is_yuv) {
                std::vector<uint8_t> y_plane;
                std::vector<uint8_t> cb_plane;
                std::vector<uint8_t> cr_plane;
                RgbToYuv(scaled, output.stream->width, output.stream->height,
                         &y_plane, &cb_plane, &cr_plane);
                const android_ycbcr& ycbcr = locked.Ycbcr();
                const int width = output.stream->width;
                const int height = output.stream->height;
                for (int y = 0; y < height; ++y) {
                    std::memcpy(static_cast<uint8_t*>(ycbcr.y) +
                                    static_cast<size_t>(y) * ycbcr.ystride,
                                y_plane.data() + static_cast<size_t>(y) * width,
                                width);
                }
                const int cw = (width + 1) / 2;
                const int ch = (height + 1) / 2;
                for (int y = 0; y < ch; ++y) {
                    for (int x = 0; x < cw; ++x) {
                        static_cast<uint8_t*>(ycbcr.cb)[
                            static_cast<size_t>(y) * ycbcr.cstride +
                            static_cast<size_t>(x) * ycbcr.chroma_step] =
                            cb_plane[static_cast<size_t>(y) * cw + x];
                        static_cast<uint8_t*>(ycbcr.cr)[
                            static_cast<size_t>(y) * ycbcr.cstride +
                            static_cast<size_t>(x) * ycbcr.chroma_step] =
                            cr_plane[static_cast<size_t>(y) * cw + x];
                    }
                }
            } else {
                const int64_t jpeg_buffer_size =
                    ComputeJpegBufferSize(output.stream->width,
                                          output.stream->height,
                                          config_.source_width,
                                          config_.source_height);
                if (jpeg_buffer_size <= kCameraBlobFooterSize) {
                    all_ok = false;
                    break;
                }
                std::vector<uint8_t> jpeg;
                bool encoded = false;
                int used_quality = 0;
                for (int quality = std::clamp(work.jpeg_quality, 50, 100);
                     quality >= 50; quality -= 10) {
                    if (EncodeJpeg(scaled, output.stream->width,
                                   output.stream->height, quality, &jpeg) &&
                        static_cast<int64_t>(jpeg.size()) + kCameraBlobFooterSize <=
                            jpeg_buffer_size) {
                        encoded = true;
                        used_quality = quality;
                        break;
                    }
                }
                if (!encoded || locked.Address() == nullptr) {
                    all_ok = false;
                    break;
                }
                uint8_t* blob = locked.Address();
                std::memcpy(blob, jpeg.data(), jpeg.size());
                // AIDL CameraBlob / camera3_jpeg_blob_v2 transport footer at the
                // very end of the gralloc BLOB buffer.  ImageReader's
                // Image_getBlobSize() reads this 8-byte footer to learn the real
                // JPEG payload size; without it CameraX saves the full padded
                // buffer (including megabytes of trailing zeros).
                uint8_t* footer =
                    blob + jpeg_buffer_size - kCameraBlobFooterSize;
                const uint32_t blob_id = kCameraBlobJpegId;
                const uint32_t blob_size = static_cast<uint32_t>(jpeg.size());
                std::memcpy(footer, &blob_id, sizeof(blob_id));
                std::memcpy(footer + sizeof(blob_id), &blob_size, sizeof(blob_size));
                __android_log_print(ANDROID_LOG_INFO, LOG_TAG,
                                    "camera %d: JPEG %ux%u %zu B in %lld B blob (q=%d)",
                                    config_.id, output.stream->width,
                                    output.stream->height, jpeg.size(),
                                    static_cast<long long>(jpeg_buffer_size),
                                    used_quality);
            }
            output.status = CAMERA3_BUFFER_STATUS_OK;
            output.release_fence = -1;
            locked.Unlock();
        }

        timespec now = {};
        clock_gettime(CLOCK_MONOTONIC, &now);
        const int64_t timestamp =
            static_cast<int64_t>(now.tv_sec) * 1000000000LL + now.tv_nsec;
        camera_metadata_t* result_metadata = BuildResultMetadata(timestamp);
        ReturnResult(work.frame_number, outputs, result_metadata, !all_ok);
    }

    void WorkerLoop() {
        for (;;) {
            WorkRequest work;
            {
                std::unique_lock<std::mutex> lock(queue_mutex_);
                queue_cv_.wait(lock, [&] {
                    return stop_worker_ || (!flushing_ && !queue_.empty());
                });
                if (stop_worker_ && queue_.empty()) return;
                if (flushing_) continue;
                work = std::move(queue_.front());
                queue_.pop_front();
                worker_active_ = true;
            }
            ProcessWork(work);
            {
                std::lock_guard<std::mutex> lock(queue_mutex_);
                worker_active_ = false;
            }
            worker_idle_cv_.notify_all();
        }
    }

    void ReturnResult(uint32_t frame_number,
                      std::vector<camera3_stream_buffer_t>& outputs,
                      camera_metadata_t* metadata, bool error) {
        if (error) {
            camera3_notify_msg_t notification = {};
            notification.type = CAMERA3_MSG_ERROR;
            notification.message.error.frame_number = frame_number;
            notification.message.error.error_stream = nullptr;
            notification.message.error.error_code = CAMERA3_MSG_ERROR_REQUEST;
            callbacks_->notify(callbacks_, &notification);
            for (auto& output : outputs) {
                output.status = CAMERA3_BUFFER_STATUS_ERROR;
                output.release_fence = output.acquire_fence;
                output.acquire_fence = -1;
            }
            if (metadata != nullptr) {
                free_camera_metadata(metadata);
                metadata = nullptr;
            }
        } else {
            camera3_notify_msg_t notification = {};
            notification.type = CAMERA3_MSG_SHUTTER;
            notification.message.shutter.frame_number = frame_number;
            camera_metadata_ro_entry entry = {};
            if (metadata != nullptr &&
                find_camera_metadata_ro_entry(metadata, ANDROID_SENSOR_TIMESTAMP,
                                              &entry) == 0 &&
                entry.count == 1) {
                notification.message.shutter.timestamp =
                    static_cast<uint64_t>(entry.data.i64[0]);
            }
            callbacks_->notify(callbacks_, &notification);
        }
        camera3_capture_result_t result = {};
        result.frame_number = frame_number;
        result.num_output_buffers = outputs.size();
        result.output_buffers = outputs.data();
        result.result = metadata;
        result.partial_result = error ? 0 : 1;
        callbacks_->process_capture_result(callbacks_, &result);
    }

    static camera_metadata_t* BuildResultMetadata(int64_t timestamp) {
        MetadataBuilder m;
        bool ok = true;
        ok &= m.AddOne(ANDROID_SENSOR_TIMESTAMP, timestamp);
        const uint8_t ae_state = ANDROID_CONTROL_AE_STATE_SEARCHING;
        const uint8_t af_state = ANDROID_CONTROL_AF_STATE_INACTIVE;
        const uint8_t awb_state = ANDROID_CONTROL_AWB_STATE_SEARCHING;
        const uint8_t lens_state = ANDROID_LENS_STATE_STATIONARY;
        ok &= m.AddOne(ANDROID_CONTROL_AE_STATE, ae_state);
        ok &= m.AddOne(ANDROID_CONTROL_AF_STATE, af_state);
        ok &= m.AddOne(ANDROID_CONTROL_AWB_STATE, awb_state);
        ok &= m.AddOne(ANDROID_LENS_STATE, lens_state);
        if (!ok) return nullptr;
        return m.Release();
    }

    static void Dump(const camera3_device_t* device, int fd) {
        auto* self = From(device);
        dprintf(fd, "nabu camera %d: %s -> %s -> %s -> %s -> %s\n",
                self->config_.id, self->config_.sensor, self->config_.csiphy,
                self->config_.csid, self->config_.rdi, self->config_.video);
    }

    static int Flush(const camera3_device_t* device) {
        auto* self = From(device);
        std::deque<WorkRequest> pending;
        {
            std::lock_guard<std::mutex> lock(self->queue_mutex_);
            self->flushing_ = true;
            self->generation_.fetch_add(1, std::memory_order_acq_rel);
            pending.swap(self->queue_);
        }
        {
            std::lock_guard<std::mutex> lock(self->mutex_);
            self->raw_capture_.Stop();
            self->configured_ = false;
        }
        // Wait until the worker has dropped/finished any request it popped
        // before flushing_ was set.  Such a request has a stale generation and
        // is returned as an error without touching the stopped pipeline.
        {
            std::unique_lock<std::mutex> lock(self->queue_mutex_);
            self->worker_idle_cv_.wait(lock, [&] { return !self->worker_active_; });
            std::deque<WorkRequest> during_flush;
            during_flush.swap(self->queue_);
            while (!during_flush.empty()) {
                pending.push_back(std::move(during_flush.front()));
                during_flush.pop_front();
            }
        }
        for (auto& work : pending) {
            if (self->callbacks_ != nullptr) {
                self->ReturnResult(work.frame_number, work.outputs, nullptr, true);
            }
        }
        pending.clear();
        {
            std::lock_guard<std::mutex> lock(self->queue_mutex_);
            std::deque<WorkRequest> tail;
            tail.swap(self->queue_);
            while (!tail.empty()) {
                pending.push_back(std::move(tail.front()));
                tail.pop_front();
            }
            self->flushing_ = false;
        }
        for (auto& work : pending) {
            if (self->callbacks_ != nullptr) {
                self->ReturnResult(work.frame_number, work.outputs, nullptr, true);
            }
        }
        pending.clear();
        self->queue_cv_.notify_all();
        return 0;
    }

    static NabuCameraDevice* From(const camera3_device_t* device) {
        return static_cast<NabuCameraDevice*>(device->priv);
    }

    static const camera3_device_ops_t kOps;

    const CameraConfig& config_;
    camera3_device_t device_ = {};
    gralloc_module_t* gralloc_ = nullptr;
    const camera3_callback_ops_t* callbacks_ = nullptr;
    camera_metadata_t* template_ = nullptr;
    RawCapture raw_capture_;
    std::vector<camera3_stream_t*> streams_;
    std::mutex mutex_;
    std::mutex queue_mutex_;
    std::condition_variable queue_cv_;
    std::condition_variable worker_idle_cv_;
    std::deque<WorkRequest> queue_;
    bool flushing_ = false;
    bool stop_worker_ = false;
    bool worker_active_ = false;
    bool configured_ = false;
    std::atomic<uint64_t> generation_{0};
    std::thread worker_;
};

const camera3_device_ops_t NabuCameraDevice::kOps = {
    NabuCameraDevice::Initialize,
    NabuCameraDevice::ConfigureStreams,
    nullptr,
    NabuCameraDevice::ConstructDefaultRequest,
    NabuCameraDevice::ProcessCaptureRequest,
    nullptr,
    NabuCameraDevice::Dump,
    NabuCameraDevice::Flush,
    nullptr,
    nullptr,
};

struct ModuleState {
    camera_metadata_t* metadata[kMaxCameras] = {};
    bool initialized = false;
};

ModuleState gModuleState;

int ModuleInit() {
    if (gModuleState.initialized) return 0;
    for (int i = 0; i < kMaxCameras; ++i) {
        gModuleState.metadata[i] = BuildStaticMetadata(kConfigs[i]);
        if (gModuleState.metadata[i] == nullptr) {
            for (int j = 0; j < i; ++j) free_camera_metadata(gModuleState.metadata[j]);
            std::memset(gModuleState.metadata, 0, sizeof(gModuleState.metadata));
            return -ENODEV;
        }
    }
    gModuleState.initialized = true;
    return 0;
}

int ModuleGetNumberOfCameras() { return kMaxCameras; }

int ModuleGetCameraInfo(int camera_id, camera_info* info) {
    if (info == nullptr || camera_id < 0 || camera_id >= kMaxCameras) return -EINVAL;
    if (!gModuleState.initialized && ModuleInit() != 0) return -ENODEV;
    std::memset(info, 0, sizeof(*info));
    info->facing = kConfigs[camera_id].facing;
    info->orientation = kConfigs[camera_id].orientation;
    info->device_version = CAMERA_DEVICE_API_VERSION_3_4;
    info->static_camera_characteristics = gModuleState.metadata[camera_id];
    info->resource_cost = 100;
    info->conflicting_devices = nullptr;
    info->conflicting_devices_length = 0;
    return 0;
}

int ModuleSetCallbacks(const camera_module_callbacks_t* callbacks) {
    return callbacks == nullptr ? -EINVAL : 0;
}

int ModuleSetTorchMode(const char*, bool) { return -ENOSYS; }

int ModuleOpen(const hw_module_t* module, const char* id, hw_device_t** device) {
    if (module == nullptr || id == nullptr || device == nullptr) return -EINVAL;
    char* end = nullptr;
    const long camera_id = std::strtol(id, &end, 10);
    if (end == id || *end != '\0' || camera_id < 0 || camera_id >= kMaxCameras) {
        return -EINVAL;
    }
    if (!gModuleState.initialized && ModuleInit() != 0) return -ENODEV;
    auto camera = std::make_unique<NabuCameraDevice>(kConfigs[camera_id]);
    if (camera->device() == nullptr) return -ENODEV;
    const int result = camera->Open(module, device);
    if (result == 0) camera.release();
    return result;
}

hw_module_methods_t gModuleMethods = {
    ModuleOpen,
};

}  // namespace

extern "C" {
camera_module_t HAL_MODULE_INFO_SYM = {
    {
        HARDWARE_MODULE_TAG,
        CAMERA_MODULE_API_VERSION_2_4,
        HARDWARE_HAL_API_VERSION,
        CAMERA_HARDWARE_MODULE_ID,
        "Nabu CAMSS RAW software-debayer camera HAL",
        "nabu-ack73",
        &gModuleMethods,
        nullptr,
    },
    ModuleGetNumberOfCameras,
    ModuleGetCameraInfo,
    ModuleSetCallbacks,
    nullptr,  // get_vendor_tag_ops: no vendor tags, avoids provider probe error
    nullptr,  // open_legacy
    ModuleSetTorchMode,
    ModuleInit,
    nullptr,
    nullptr,
};  // extern "C"
}
