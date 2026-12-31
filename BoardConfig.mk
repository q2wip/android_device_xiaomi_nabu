#
# Copyright (C) 2021 The LineageOS Project
#
# SPDX-License-Identifier: Apache-2.0
#

DEVICE_PATH := device/xiaomi/nabu_ack73

# Explicit ACK 7.3 isolated build variant. The default device/xiaomi/nabu
# (4.14 + local KSU/ntsync) tree is intentionally left untouched.

# A/B
AB_OTA_UPDATER := true

AB_OTA_PARTITIONS += \
    boot \
    dtbo \
    odm \
    product \
    system \
    system_ext \
    vbmeta \
    vbmeta_system \
    vendor_boot \
    vendor

# APEX
DEXPREOPT_GENERATE_APEX_IMAGE := true

# Architecture
TARGET_ARCH := arm64
TARGET_ARCH_VARIANT := armv8-2a-dotprod
TARGET_CPU_ABI := arm64-v8a
TARGET_CPU_ABI2 :=
TARGET_CPU_VARIANT := cortex-a76

# ACK 7.3 variant builds 64-bit only. Enabling TARGET_2ND_ARCH=arm makes Soong
# instantiate arm variants for every module in the shared tree; the unused MTK
# vendor/xiaomi/libmali-r54 Android.bp has arm variants whose dependencies
# (libFrameRecord/libDefaultFpsActor/libNoFpsActor) are 64-bit only, which
# aborts soong_build analysis for any 32-bit product in this tree.
TARGET_SUPPORTS_32_BIT_APPS := false
TARGET_SUPPORTS_64_BIT_APPS := true

# Art
WITH_DEXPREOPT_DEBUG_INFO := false
DEX_PREOPT_DEFAULT := generate-vdex-and-image
USE_DEX2OAT_DEBUG := false

# Audio
AUDIO_FEATURE_ENABLED_AHAL_EXT := false
AUDIO_FEATURE_ENABLED_GKI := true
AUDIO_FEATURE_ENABLED_EXT_AMPLIFIER := true
AUDIO_FEATURE_ENABLED_DLKM := true
AUDIO_FEATURE_ENABLED_DS2_DOLBY_DAP := false
AUDIO_FEATURE_ENABLED_COMPRESS_VOIP := false
AUDIO_FEATURE_ENABLED_CON_THREAD := true
AUDIO_FEATURE_ENABLED_DTS_EAGLE := false
AUDIO_FEATURE_ENABLED_DYNAMIC_LOG := false
AUDIO_FEATURE_ENABLED_VBAT_MONITOR := false
AUDIO_FEATURE_ENABLED_SND_MONITOR := true
AUDIO_FEATURE_ENABLED_EXTENDED_COMPRESS_FORMAT := true
AUDIO_FEATURE_ENABLED_EXTN_FORMATS := true
AUDIO_FEATURE_ENABLED_FM_POWER_OPT := false
AUDIO_FEATURE_ENABLED_GEF_SUPPORT := true
AUDIO_FEATURE_ENABLED_HDMI_SPK := true
AUDIO_FEATURE_ENABLED_HW_ACCELERATED_EFFECTS := false
AUDIO_FEATURE_ENABLED_INSTANCE_ID := true
AUDIO_FEATURE_ENABLED_NT_PAUSE_TIMEOUT := true
AUDIO_FEATURE_ENABLED_PROXY_DEVICE := true
AUDIO_FEATURE_ENABLED_SSR := true
BOARD_SUPPORTS_QAHW := false
BOARD_SUPPORTS_SOUND_TRIGGER := false
BOARD_USES_ALSA_AUDIO := true
USE_CUSTOM_AUDIO_POLICY := 1

# Camera
TARGET_USES_QTI_CAMERA_DEVICE := true
# Set true when building with ACK 7.3 QTI Spectra ISP kernel + gralloc bridge
# Default true for the S102-final integration; set false to fall back to camera.nabu.
TARGET_USES_QTI_CAMERA_ISP ?= true

# Display
TARGET_SCREEN_DENSITY := 340
HWUI_COMPILE_FOR_PERF := true
TARGET_USES_VULKAN := true

# Media
TARGET_USES_ION := true

# Filesystem
TARGET_FS_CONFIG_GEN := $(DEVICE_PATH)/config.fs

# Kernel
BOARD_BOOT_HEADER_VERSION := 3
BOARD_KERNEL_BASE := 0x00000000
BOARD_KERNEL_PAGESIZE := 4096
BOARD_KERNEL_CMDLINE := androidboot.hardware=qcom androidboot.memcg=1 lpm_levels.sleep_disabled=1 msm_rtb.filter=0x237 service_locator.enable=1 swiotlb=2048 loop.max_part=7 androidboot.usbcontroller=a600000.usb kpti=off
BOARD_KERNEL_CMDLINE += androidboot.init_fatal_reboot_target=recovery cgroup_disable=pressure ramoops_memreserve=4M
# ACK 7.3 M3 bring-up debug flags; SELinux now boots Enforcing by default (S118-A6).
# Remove fw_devlink/clk_ignore_unused/pd_ignore_unused before production (M3/M4 lists).
BOARD_KERNEL_CMDLINE += fw_devlink=permissive clk_ignore_unused pd_ignore_unused deferred_probe_timeout=120 printk.devkmsg=on
BOARD_KERNEL_IMAGE_NAME := Image.gz
BOARD_INCLUDE_DTB_IN_BOOTIMG := true
# ACK 7.3 uses a single complete nabu DTB (no overlay .dtbo sources).
# Avoid kernel.mk running mkdtboimg with empty input; ship a true no-op dtbo
# (4 KiB zero image, padded/signed to 32 MiB by avbtool). The old prebuilt
# contained generic sm8150 simulator/mtp/cdp overlays which corrupted the
# unified DTB and prevented slot B from booting (S141).
BOARD_KERNEL_SEPARATED_DTBO := false
BOARD_PREBUILT_DTBOIMAGE := $(DEVICE_PATH)/prebuilt/dtbo-m3.img
BOARD_MKBOOTIMG_ARGS += --header_version $(BOARD_BOOT_HEADER_VERSION)
# ACK android18-7.3 (Linux 7.3). Offline integration keeps the 4.14 tree
# (kernel/xiaomi/nabu + local KSU patches) untouched and exposes the M2/M3 tree
# as kernel/xiaomi/nabu-7.3 (symlink to ~/nabu-ack73/common at build time).
TARGET_KERNEL_SOURCE := kernel/xiaomi/nabu-7.3
# Only *.config fragments after gki_defconfig are merged by kernel.mk
# (db845c_gki.fragment has been renamed/copied as vendor/db845c_gki.config).
TARGET_KERNEL_CONFIG := \
    gki_defconfig \
    vendor/db845c_gki.config \
    vendor/xiaomi_sm8150.config \
    vendor/nabu.config \
    vendor/nabu-flathub.config \
    vendor/nabu-droidspaces.config
# arch/arm64/boot/dts-relative paths; prevents dtb.img from concatenating every qcom board.
# S107: the unified S102 DTB includes QTI Spectra camera, NPU and CDSP
# coherence nodes required by the integrated kernel modules.
TARGET_KERNEL_DTB := qcom/sm8150-xiaomi-nabu-s102.dtb
TARGET_DTB_LIST_WILDCARD := qcom/sm8150-xiaomi-nabu-s102

TARGET_KERNEL_NO_GCC := true

# Kernel modules (ACK 7.3). nabu has no vendor_dlkm; kernel.mk falls back to
# /vendor/lib/modules and writes modules.load from BOARD_VENDOR_KERNEL_MODULES_LOAD.
BOARD_VENDOR_KERNEL_MODULES_LOAD := $(strip $(shell cat $(DEVICE_PATH)/modules/modules.load))
BOARD_VENDOR_RAMDISK_KERNEL_MODULES_LOAD := $(strip $(shell cat $(DEVICE_PATH)/modules/modules.load.vendor_boot))
BOARD_VENDOR_RAMDISK_RECOVERY_KERNEL_MODULES_LOAD := $(strip $(shell cat $(DEVICE_PATH)/modules/modules.load.recovery))
# Recovery-only module options in the vendor_boot ramdisk (/lib/modules/modules.options):
# msm binds as display-only KMS without Adreno GPU component/firmware.
BOARD_VENDOR_RAMDISK_KERNEL_MODULES_OPTIONS_FILE := $(DEVICE_PATH)/modules/modules.options.recovery
# nt36523_ts is staged in the ramdisk but loaded later by init.recovery.qcom.rc
# (display must be up and the touch firmware reachable before its probe).
BOOT_KERNEL_MODULES := $(BOARD_VENDOR_RAMDISK_RECOVERY_KERNEL_MODULES_LOAD) $(BOARD_VENDOR_RAMDISK_KERNEL_MODULES_LOAD) nt36523_ts.ko
# BOARD_VENDOR_KERNEL_MODULES (absolute .ko paths) is optional; xaga-style
# kernel.mk installs all built modules and only auto-loads modules.load.

# Kernel LTO
# The base sm8150 defconfig disables ThinLTO, so vmlinux was linked with full
# clang LTO and ld.lld got OOM-killed on this 30 GiB host. ThinLTO splits the
# link into per-module backends and fits comfortably in RAM.
KERNEL_LTO := thin
# Rust ThinLTO + DEBUG_INFO_BTF cannot exclude Rust CUs with pahole 1.25;
# same flags as xaga BoardConfigCommon.mk and M2 build.
TARGET_KERNEL_ADDITIONAL_FLAGS += KRUSTFLAGS=-Cdebuginfo=0
TARGET_KERNEL_ADDITIONAL_FLAGS += KBUILD_GENDWARFKSYMS_STABLE=1

# Partitions
BOARD_FLASH_BLOCK_SIZE := 262144 # (BOARD_KERNEL_PAGESIZE * 64)
BOARD_BOOTIMAGE_PARTITION_SIZE := 134217728
BOARD_DTBOIMG_PARTITION_SIZE := 33554432
BOARD_VENDOR_BOOTIMAGE_PARTITION_SIZE := 100663296
BOARD_USES_METADATA_PARTITION := true

SSI_PARTITIONS := product system system_ext
TREBLE_PARTITIONS := odm vendor
ALL_PARTITIONS := $(SSI_PARTITIONS) $(TREBLE_PARTITIONS)

$(foreach p, $(call to-upper, $(SSI_PARTITIONS)), \
    $(eval BOARD_$(p)IMAGE_FILE_SYSTEM_TYPE := ext4))

$(foreach p, $(call to-upper, $(TREBLE_PARTITIONS)), \
    $(eval BOARD_$(p)IMAGE_FILE_SYSTEM_TYPE := erofs))

$(foreach p, $(call to-upper, $(ALL_PARTITIONS)), \
    $(eval TARGET_COPY_OUT_$(p) := $(call to-lower, $(p))))

# Partitions - dynamic
BOARD_SUPER_PARTITION_SIZE := 9126805504
BOARD_QTI_DYNAMIC_PARTITIONS_SIZE := 9122611200 # (BOARD_SUPER_PARTITION_SIZE - 4MB)
BOARD_SUPER_PARTITION_GROUPS := qti_dynamic_partitions
BOARD_QTI_DYNAMIC_PARTITIONS_PARTITION_LIST := $(ALL_PARTITIONS)
BOARD_USERDATAIMAGE_FILE_SYSTEM_TYPE := f2fs

# This would get enabled based on the build flag WITH_GMS & WITHOUT_RESERVED_SIZE.
-include vendor/lineage/config/BoardConfigReservedSize.mk

# Platform
BOARD_VENDOR := xiaomi
QCOM_BOARD_PLATFORMS += msmnile
BOARD_USES_QCOM_HARDWARE := true
TARGET_BOARD_PLATFORM := msmnile
TARGET_BOOTLOADER_BOARD_NAME := nabu

# Properties
TARGET_ODM_PROP += $(DEVICE_PATH)/odm.prop
TARGET_PRODUCT_PROP += $(DEVICE_PATH)/product.prop
TARGET_SYSTEM_PROP += $(DEVICE_PATH)/system.prop
TARGET_VENDOR_PROP += $(DEVICE_PATH)/vendor.prop

# Recovery
BOARD_INCLUDE_RECOVERY_DTBO := true
TARGET_NO_RECOVERY := true
TARGET_RECOVERY_FSTAB := $(DEVICE_PATH)/rootdir/etc/fstab.qcom
# S139: override recovery bootctl HAL with BSG prebuilt in vendor_boot ramdisk.
BOARD_RECOVERY_IMAGE_PREPARE += mkdir -p $(TARGET_RECOVERY_ROOT_OUT)/system/bin/hw && cp -f $(DEVICE_PATH)/prebuilt/bootctl/android.hardware.boot-service.qti.recovery $(TARGET_RECOVERY_ROOT_OUT)/system/bin/hw/android.hardware.boot-service.qti.recovery && chmod 0755 $(TARGET_RECOVERY_ROOT_OUT)/system/bin/hw/android.hardware.boot-service.qti.recovery
TARGET_RECOVERY_PIXEL_FORMAT := RGBX_8888
TARGET_USERIMAGES_USE_F2FS := true

# Releasetools
TARGET_RELEASETOOLS_EXTENSIONS := $(DEVICE_PATH)

# Security patch level
VENDOR_SECURITY_PATCH := 2024-12-01

# Sepolicy
include device/qcom/sepolicy_vndr/SEPolicy.mk

# render-fix: variant-only mirror of QCOM legacy-um/generic/vendor/common
# Replaces only that directory in BOARD_VENDOR_SEPOLICY_DIRS; the mirror's
# file_contexts changes only /dev/dri/renderD128 to gpu_device, keeping card0.
BOARD_VENDOR_SEPOLICY_DIRS := $(patsubst device/qcom/sepolicy_vndr/legacy-um/generic/vendor/common,$(DEVICE_PATH)/display/sepolicy-qcom-common,$(BOARD_VENDOR_SEPOLICY_DIRS))

include device/lineage/sepolicy/libion/sepolicy.mk
include device/lineage/sepolicy/libperfmgr/sepolicy.mk
SYSTEM_EXT_PRIVATE_SEPOLICY_DIRS += $(DEVICE_PATH)/sepolicy/private
SYSTEM_EXT_PUBLIC_SEPOLICY_DIRS += $(DEVICE_PATH)/sepolicy/public
BOARD_VENDOR_SEPOLICY_DIRS += $(DEVICE_PATH)/sepolicy/vendor
# Mainline DRM/minigbm display policy. Appended after the QCOM/variant dirs so
# its /dev/dri/renderD128 gpu_device label overrides the legacy graphics_device
# label in qcom legacy-um file_contexts.
BOARD_VENDOR_SEPOLICY_DIRS += \
    $(DEVICE_PATH)/display/sepolicy \
    external/minigbm/cros_gralloc/sepolicy
BUILD_BROKEN_VENDOR_PROPERTY_NAMESPACE := true

# Treble
BOARD_VNDK_VERSION := current

# Verified Boot
BOARD_AVB_ENABLE := true

ifneq (,$(AVB_CUSTOM_KEY_PATH))
BOARD_AVB_ALGORITHM := $(AVB_CUSTOM_ALGORITHM)
BOARD_AVB_KEY_PATH := $(AVB_CUSTOM_KEY_PATH)
else
AVB_CUSTOM_ALGORITHM := SHA256_RSA4096
AVB_CUSTOM_KEY_PATH := external/avb/test/data/testkey_rsa4096.pem
endif

ifneq ($(WITH_AVB),true)
BOARD_AVB_MAKE_VBMETA_IMAGE_ARGS += --flags 3
endif

BOARD_AVB_RECOVERY_KEY_PATH :=  $(AVB_CUSTOM_KEY_PATH)
BOARD_AVB_RECOVERY_ALGORITHM := $(AVB_CUSTOM_ALGORITHM)
BOARD_AVB_RECOVERY_ROLLBACK_INDEX := 1
BOARD_AVB_RECOVERY_ROLLBACK_INDEX_LOCATION := 1
BOARD_AVB_VBMETA_SYSTEM := $(SSI_PARTITIONS)
BOARD_AVB_VBMETA_SYSTEM_KEY_PATH := $(AVB_CUSTOM_KEY_PATH)
BOARD_AVB_VBMETA_SYSTEM_ALGORITHM := $(AVB_CUSTOM_ALGORITHM)
BOARD_AVB_VBMETA_SYSTEM_ROLLBACK_INDEX := $(PLATFORM_SECURITY_PATCH_TIMESTAMP)
BOARD_AVB_VBMETA_SYSTEM_ROLLBACK_INDEX_LOCATION := 1
BOARD_MOVE_GSI_AVB_KEYS_TO_VENDOR_BOOT := true
BOARD_MOVE_RECOVERY_RESOURCES_TO_VENDOR_BOOT := true

# VINTF
# The first matrix input carries non-<hal> entries; declare the Linux 7.3 kernel
# there because the A17 framework matrices only go up to 6.18.
DEVICE_FRAMEWORK_COMPATIBILITY_MATRIX_FILE := \
    $(DEVICE_PATH)/vintf/kernel_compatibility_matrix.xml \
    $(DEVICE_FRAMEWORK_COMPATIBILITY_MATRIX_FILE)
DEVICE_FRAMEWORK_COMPATIBILITY_MATRIX_FILE += \
    hardware/qcom-caf/common/vendor_framework_compatibility_matrix.xml \
    hardware/xiaomi/vintf/xiaomi_framework_compatibility_matrix.xml \
    $(DEVICE_PATH)/vintf/nabu_framework_compatibility_matrix.xml
DEVICE_MATRIX_FILE += hardware/qcom-caf/common/compatibility_matrix.xml
# Dedicated ACK 7.3 device manifest entry point. The 7.3 manifest content is
# owned by the init/sepolicy/manifest integration work and expected at
# device/xiaomi/nabu_ack73/manifest-nabu-ack73.xml. Until that file exists,
# fall back to the copied firstbuild manifest.xml so this tree stays parseable.
ACK73_DEVICE_MANIFEST := $(DEVICE_PATH)/manifest-nabu-ack73.xml
ifeq (,$(wildcard $(ACK73_DEVICE_MANIFEST)))
ACK73_DEVICE_MANIFEST := $(DEVICE_PATH)/manifest.xml
endif
DEVICE_MANIFEST_FILE += $(ACK73_DEVICE_MANIFEST)

# Wi-Fi
BOARD_WLAN_DEVICE := qcwcn
BOARD_HOSTAPD_DRIVER := NL80211
BOARD_HOSTAPD_PRIVATE_LIB := lib_driver_cmd_$(BOARD_WLAN_DEVICE)
BOARD_WPA_SUPPLICANT_DRIVER := NL80211
BOARD_WPA_SUPPLICANT_PRIVATE_LIB := lib_driver_cmd_$(BOARD_WLAN_DEVICE)
BOARD_WPA_SUPPLICANT_PRIVATE_LIB_EVENT := "ON"
WIFI_DRIVER_DEFAULT := qca_cld3
# ACK 7.3: mainline ath10k_snoc creates wlan0 via nl80211; there is no QTI
# /dev/wlan node. Compile out libwifi-hal's driver_state toggle so Wi-Fi
# start does not fail on a missing /dev/wlan before reaching the driver.
WIFI_DRIVER_STATE_CTRL_PARAM :=
WIFI_FEATURE_HOSTAPD_11AX := true
WIFI_DRIVER_STATE_OFF :=
WIFI_DRIVER_STATE_ON :=
WIFI_HAL_INTERFACE_COMBINATIONS := {{{STA}, 1}, {{AP}, 1}}, {{{STA}, 1}, {{P2P, NAN}, 1}}
WIFI_HIDL_UNIFIED_SUPPLICANT_SERVICE_RC_ENTRY := true
WPA_SUPPLICANT_VERSION := VER_0_8_X

# GPU/DRM firmware path and Mesa Freedreno/Turnip build configuration.
include device/xiaomi/nabu_ack73/gpu/BoardConfigGpu.mk

# Inherit the proprietary files
include vendor/xiaomi/nabu/BoardConfigVendor.mk
