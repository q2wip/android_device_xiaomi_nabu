#
# Copyright (C) 2026 The LineageOS Project
#
# SPDX-License-Identifier: Apache-2.0
#

# ACK 7.3 (Linux 7.3) mainline DRM display stack for nabu_ack73.
#
# Composer:  external/drm_hwcomposer APEX (AIDL composer3 V5, HWC3)
# Allocator: external/minigbm AIDL allocator V3 (AIDL IAllocator/default)
# Mapper:    external/minigbm IMapper stable-c V5 (mapper.minigbm)
# Legacy:    external/minigbm gralloc0 module (ro.hardware.gralloc=minigbm)
#
# Included from device.mk after the QTI SDM composer/gralloc package block is
# removed; see display/wire-display.patch.

# external/minigbm selects its DRM backend through the Soong config namespace
# "minigbm", variable "platform".  "msm" compiles DRV_MSM and
# HAS_DMABUF_SYSTEM_HEAP into libminigbm_gralloc.so, which is linked by both
# the AIDL allocator service and mapper.minigbm.
$(call soong_config_set,minigbm,platform,msm)

PRODUCT_PACKAGES += \
    com.android.hardware.graphics.composer.drm_hwcomposer \
    android.hardware.graphics.allocator-service.minigbm \
    mapper.minigbm \
    gralloc.minigbm \
    libminigbm_gralloc_nabu

# Select minigbm for legacy gralloc0 callers (hw_get_module("gralloc")) and
# pin drm_hwcomposer to the display KMS card node.  With
# msm separate_gpu_kms=1 the GPU is card0 and the display subsystem (DPU/DSI)
# is card1; opening card0 leaves drm_hwcomposer in headless 1024x768 mode.
# GBM allocations use the GPU render node (/dev/dri/renderD128), not the KMS card.
# Android 17 reports brightnessMinimum=0 to the composer, so the framework can
# request brightness 0.0 at the bottom of the slider; clamp to the framework
# minimum (config_screenBrightnessSettingMinimumFloat) instead of turning the
# backlight off via a zero sysfs brightness.
PRODUCT_VENDOR_PROPERTIES += \
    ro.hardware.gralloc=minigbm \
    vendor.hwc.drm.device=/dev/dri/card1 \
    vendor.hwc.drm.min_display_brightness=0.005376344
