#
# Copyright (C) 2021 The LineageOS Project
#
# SPDX-License-Identifier: Apache-2.0
#

# Setup dalvik vm configs
$(call inherit-product, frameworks/native/build/phone-xhdpi-8192-dalvik-heap.mk)

# A/B
$(call inherit-product, $(SRC_TARGET_DIR)/product/virtual_ab_ota.mk)

# Inherit Window Extensions
$(call inherit-product, $(SRC_TARGET_DIR)/product/window_extensions.mk)

# Enable project quotas and casefolding for emulated storage without sdcardfs
$(call inherit-product, $(SRC_TARGET_DIR)/product/emulated_storage.mk)

# Conditionally inherit GMS makefiles
ifneq ("$(wildcard vendor/gapps/arm64/arm64-vendor.mk)", "")
$(call inherit-product, vendor/gapps/arm64/arm64-vendor.mk)
$(warning Gapps directory was found, They'll be bundled in.)
WITHOUT_RESERVED_SIZE=true
WITH_GMS=true
endif

# Conditionally inherit Viper4AndroidFX & disable audioFX.
ifneq ("$(wildcard packages/apps/ViPER4AndroidFX/config.mk)", "")
$(warning Enabling Viper4Android audio effect.)
$(call inherit-product, packages/apps/ViPER4AndroidFX/config.mk)
TARGET_EXCLUDES_AUDIOFX := true
endif

# Symlinks
$(call inherit-product, device/xiaomi/nabu_ack73/symlink/targets.mk)

# Shipping API level
PRODUCT_SHIPPING_API_LEVEL := 30

AB_OTA_POSTINSTALL_CONFIG += \
    RUN_POSTINSTALL_system=true \
    POSTINSTALL_PATH_system=system/bin/otapreopt_script \
    FILESYSTEM_TYPE_system=ext4 \
    POSTINSTALL_OPTIONAL_system=true

AB_OTA_POSTINSTALL_CONFIG += \
    RUN_POSTINSTALL_vendor=true \
    POSTINSTALL_PATH_vendor=bin/checkpoint_gc \
    FILESYSTEM_TYPE_vendor=erofs \
    POSTINSTALL_OPTIONAL_vendor=true

PRODUCT_PACKAGES += \
    checkpoint_gc \
    otapreopt_script

PRODUCT_PACKAGES += \
    update_engine \
    update_engine_sideload \
    update_verifier

# Permissions
PRODUCT_COPY_FILES += \
    frameworks/native/data/etc/android.hardware.audio.low_latency.xml:$(TARGET_COPY_OUT_VENDOR)/etc/permissions/android.hardware.audio.low_latency.xml \
    frameworks/native/data/etc/android.hardware.audio.pro.xml:$(TARGET_COPY_OUT_VENDOR)/etc/permissions/android.hardware.audio.pro.xml \
    frameworks/native/data/etc/android.hardware.bluetooth.xml:$(TARGET_COPY_OUT_VENDOR)/etc/permissions/android.hardware.bluetooth.xml \
    frameworks/native/data/etc/android.hardware.bluetooth_le.xml:$(TARGET_COPY_OUT_VENDOR)/etc/permissions/android.hardware.bluetooth_le.xml \
    frameworks/native/data/etc/android.hardware.camera.xml:$(TARGET_COPY_OUT_VENDOR)/etc/permissions/android.hardware.camera.xml \
    frameworks/native/data/etc/android.hardware.camera.front.xml:$(TARGET_COPY_OUT_VENDOR)/etc/permissions/android.hardware.camera.front.xml \
    frameworks/native/data/etc/android.hardware.opengles.aep.xml:$(TARGET_COPY_OUT_VENDOR)/etc/permissions/android.hardware.opengles.aep.xml \
    frameworks/native/data/etc/android.software.opengles.deqp.level-2020-03-01.xml:$(TARGET_COPY_OUT_VENDOR)/etc/permissions/android.software.opengles.deqp.level.xml \
    frameworks/native/data/etc/android.hardware.sensor.accelerometer.xml:$(TARGET_COPY_OUT_VENDOR)/etc/permissions/android.hardware.sensor.accelerometer.xml \
    frameworks/native/data/etc/android.hardware.sensor.compass.xml:$(TARGET_COPY_OUT_VENDOR)/etc/permissions/android.hardware.sensor.compass.xml \
    frameworks/native/data/etc/android.hardware.sensor.gyroscope.xml:$(TARGET_COPY_OUT_VENDOR)/etc/permissions/android.hardware.sensor.gyroscope.xml \
    frameworks/native/data/etc/android.hardware.sensor.light.xml:$(TARGET_COPY_OUT_VENDOR)/etc/permissions/android.hardware.sensor.light.xml \
    frameworks/native/data/etc/android.hardware.touchscreen.multitouch.jazzhand.xml:$(TARGET_COPY_OUT_VENDOR)/etc/permissions/android.hardware.touchscreen.multitouch.jazzhand.xml \
    frameworks/native/data/etc/android.hardware.usb.accessory.xml:$(TARGET_COPY_OUT_VENDOR)/etc/permissions/android.hardware.usb.accessory.xml \
    frameworks/native/data/etc/android.hardware.usb.host.xml:$(TARGET_COPY_OUT_VENDOR)/etc/permissions/android.hardware.usb.host.xml \
    frameworks/native/data/etc/android.hardware.vulkan.compute-0.xml:$(TARGET_COPY_OUT_VENDOR)/etc/permissions/android.hardware.vulkan.compute-0.xml \
    frameworks/native/data/etc/android.hardware.vulkan.level-1.xml:$(TARGET_COPY_OUT_VENDOR)/etc/permissions/android.hardware.vulkan.level-1.xml \
    frameworks/native/data/etc/android.hardware.vulkan.version-1_3.xml:$(TARGET_COPY_OUT_VENDOR)/etc/permissions/android.hardware.vulkan.version-1_3.xml \
    frameworks/native/data/etc/android.software.vulkan.deqp.level-2020-03-01.xml:$(TARGET_COPY_OUT_VENDOR)/etc/permissions/android.software.vulkan.deqp.level.xml \
    frameworks/native/data/etc/android.hardware.wifi.rtt.xml:$(TARGET_COPY_OUT_VENDOR)/etc/permissions/android.hardware.wifi.rtt.xml \
    frameworks/native/data/etc/android.hardware.wifi.direct.xml:$(TARGET_COPY_OUT_VENDOR)/etc/permissions/android.hardware.wifi.direct.xml \
    frameworks/native/data/etc/android.hardware.wifi.passpoint.xml:$(TARGET_COPY_OUT_VENDOR)/etc/permissions/android.hardware.wifi.passpoint.xml \
    frameworks/native/data/etc/android.hardware.wifi.xml:$(TARGET_COPY_OUT_VENDOR)/etc/permissions/android.hardware.wifi.xml \
    frameworks/native/data/etc/android.hardware.ethernet.xml:$(TARGET_COPY_OUT_VENDOR)/etc/permissions/android.hardware.ethernet.xml \
    frameworks/native/data/etc/android.software.ipsec_tunnels.xml:$(TARGET_COPY_OUT_VENDOR)/etc/permissions/android.software.ipsec_tunnels.xml \
    frameworks/native/data/etc/android.software.ipsec_tunnel_migration.xml:$(TARGET_COPY_OUT_VENDOR)/etc/permissions/android.software.ipsec_tunnel_migration.xml \
    frameworks/native/data/etc/android.software.midi.xml:$(TARGET_COPY_OUT_VENDOR)/etc/permissions/android.software.midi.xml \
    frameworks/native/data/etc/android.software.sip.voip.xml:$(TARGET_COPY_OUT_VENDOR)/etc/permissions/android.software.sip.voip.xml \
    frameworks/native/data/etc/handheld_core_hardware.xml:$(TARGET_COPY_OUT_VENDOR)/etc/permissions/handheld_core_hardware.xml \
    frameworks/native/data/etc/android.software.device_admin.xml:$(TARGET_COPY_OUT_VENDOR)/etc/permissions/android.software.device_admin.xml \
    frameworks/native/data/etc/android.software.managed_users.xml:$(TARGET_COPY_OUT_VENDOR)/etc/permissions/android.software.managed_users.xml \
    frameworks/native/data/etc/android.software.verified_boot.xml:$(TARGET_COPY_OUT_VENDOR)/etc/permissions/android.software.verified_boot.xml \
    $(LOCAL_PATH)/configs/android-removed-permissions.xml:$(TARGET_COPY_OUT_VENDOR)/etc/permissions/android-removed-permissions.xml

# Add external hardware midi support
PRODUCT_COPY_FILES += \
    $(LOCAL_PATH)/configs/android.hardware.midi.xml:$(TARGET_COPY_OUT_VENDOR)/etc/permissions/android.hardware.midi.xml

# Device is a Tablet
PRODUCT_CHARACTERISTICS := tablet,nosdcard
TARGET_SCREEN_HEIGHT := 2560
TARGET_SCREEN_WIDTH := 1600

# AAPT config
PRODUCT_AAPT_CONFIG := normal
PRODUCT_AAPT_PREF_CONFIG := xxxhdpi
PRODUCT_AAPT_PREBUILT_DPI := xxxhdpi

# Boot control
PRODUCT_PACKAGES += \
    android.hardware.boot-service.qti \
    android.hardware.boot-service.qti.recovery

# S139/S143: prebuilt BSG boot control HAL override (service vendor.boot-qti
# is overridden to run this binary directly in init.nabu-ack73.rc).
PRODUCT_PACKAGES += \
    android.hardware.boot-service.qti_nabu

$(call soong_config_set_bool,QTI_GPT_UTILS,USE_BSG_FRAMEWORK,false)

# ART
ART_BUILD_TARGET_NDEBUG := true
ART_BUILD_TARGET_DEBUG := false
ART_BUILD_HOST_NDEBUG := true
ART_BUILD_HOST_DEBUG := false
PRODUCT_MINIMIZE_JAVA_DEBUG_INFO := true
PRODUCT_ART_TARGET_INCLUDE_DEBUG_BUILD := false

# Audio
PRODUCT_PACKAGES += \
    android.hardware.audio@7.1-impl \
    android.hardware.audio.effect@7.0-impl \
    android.hardware.audio.service

PRODUCT_PACKAGES += \
    audio.primary.msmnile \
    audio.r_submix.default \
    audio.usb.default

# Audio Amplifier.
PRODUCT_PACKAGES += \
    audio_amplifier.qcom

# Audio debug tools (tinymix.vendor provides /vendor/bin/tinymix for vendor scripts)
PRODUCT_PACKAGES += \
    tinycap2 \
    tinymix.vendor \
    tinymix2 \
    tinypcminfo2 \
    tinyplay2

PRODUCT_PACKAGES += \
    audioadsprpcd \
    liba2dpoffload \
    libaudiopreprocessing \
    libbundlewrapper \
    libcomprcapture \
    libdownmix \
    libdynproc \
    libeffectproxy \
    libexthwplugin \
    libhdmiedid \
    libhfp \
    libldnhncr \
    libqcompostprocbundle \
    libqcomvisualizer \
    libqcomvoiceprocessing \
    libreverbwrapper \
    libsndmonitor \
    libspkrprot \
    libvisualizer \
    libssrec \
    libvolumelistener

# Audio configs
PRODUCT_COPY_FILES += \
    $(call find-copy-subdir-files,*,$(LOCAL_PATH)/audio/,$(TARGET_COPY_OUT_VENDOR)/etc)

# Audio policy configs
PRODUCT_COPY_FILES += \
    frameworks/av/services/audiopolicy/config/audio_policy_volumes.xml:$(TARGET_COPY_OUT_VENDOR)/etc/audio_policy_volumes.xml \
    frameworks/av/services/audiopolicy/config/bluetooth_audio_policy_configuration_7_0.xml:$(TARGET_COPY_OUT_VENDOR)/etc/bluetooth_audio_policy_configuration.xml \
    frameworks/av/services/audiopolicy/config/default_volume_tables.xml:$(TARGET_COPY_OUT_VENDOR)/etc/default_volume_tables.xml \
    frameworks/av/services/audiopolicy/config/r_submix_audio_policy_configuration.xml:$(TARGET_COPY_OUT_VENDOR)/etc/r_submix_audio_policy_configuration.xml \
    frameworks/av/services/audiopolicy/config/usb_audio_policy_configuration.xml:$(TARGET_COPY_OUT_VENDOR)/etc/usb_audio_policy_configuration.xml

# Bluetooth
# ACK 7.3: AOSP AIDL HCI HAL (android.hardware.bluetooth.IBluetoothHci/default).
# It attaches to the kernel hci_uart serdev hci0 through HCI_CHANNEL_USER and
# /dev/rfkill; the stock QTI HIDL HAL (vendor.bluetooth-1-0-qti) expects 4.14
# /dev/ttyHS0 + /dev/btpower and remains disabled in init.nabu-ack73.rc.
# android.hardware.bluetooth.audio-impl is packaged in com.android.hardware.audio
# APEX (including its VINTF fragment); do not also install the standalone vendor
# copy or checkvintf fails with duplicate IBluetoothAudioProviderFactory/default.
PRODUCT_PACKAGES += \
    audio.bluetooth.default \
    android.hardware.bluetooth-service.default \
    android.hardware.bluetooth@1.0.vendor \
    vendor.qti.hardware.bluetooth_audio@2.0.vendor \
    vendor.qti.hardware.btconfigstore@1.0.vendor \
    vendor.qti.hardware.btconfigstore@2.0.vendor

# Bluetooth: S114 HFP battery-level fallback APK override.
# Installed at /vendor/etc/bluetooth_nabu/app/Bluetooth@CP2A.260605.016;
# init post-fs-data bind-mounts the app directory over /apex/com.android.bt/app.
PRODUCT_PACKAGES += \
    Bluetooth_nabu

# Camera
# BoardConfig.mk is evaluated after device.mk in the Android build, so the
# default for this product-phase branch must be set here; override with
# TARGET_USES_QTI_CAMERA_ISP=false to fall back to camera.nabu.
TARGET_USES_QTI_CAMERA_ISP ?= true

PRODUCT_PACKAGES += \
    android.hardware.camera.provider-service.lineage \
    libcamx_gralloc_shim \
    camera.nabu

ifeq ($(TARGET_USES_QTI_CAMERA_ISP),true)
PRODUCT_VENDOR_PROPERTIES += \
    ro.hardware.camera=qcom

PRODUCT_COPY_FILES += \
    frameworks/native/data/etc/android.hardware.camera.flash-autofocus.xml:$(TARGET_COPY_OUT_VENDOR)/etc/permissions/android.hardware.camera.flash-autofocus.xml \
    frameworks/native/data/etc/android.hardware.camera.full.xml:$(TARGET_COPY_OUT_VENDOR)/etc/permissions/android.hardware.camera.full.xml \
    frameworks/native/data/etc/android.hardware.camera.raw.xml:$(TARGET_COPY_OUT_VENDOR)/etc/permissions/android.hardware.camera.raw.xml
else
# Fallback: ACK 7.3 mainline CAMSS V4L2 software camera3 HAL (device/xiaomi/nabu_ack73/camera)
PRODUCT_VENDOR_PROPERTIES += \
    ro.hardware.camera=nabu
endif

PRODUCT_PACKAGES += \
    libcamera2ndk_vendor \
    libdng_sdk.vendor \
    libpiex_shim \
    libgui_vendor \
    libstdc++_vendor \
    vendor.qti.hardware.camera.device@1.0.vendor \
    vendor.qti.hardware.camera.postproc@1.0.vendor

# Charger
PRODUCT_PACKAGES += \
    libsuspend

# Component overrides
PRODUCT_COPY_FILES += \
    $(LOCAL_PATH)/configs/component-overrides.xml:$(TARGET_COPY_OUT_VENDOR)/etc/sysconfig/component-overrides.xml

# Device-specific settings
PRODUCT_PACKAGES += \
    XiaomiPad5HwCtrl

# Dex
PRODUCT_ART_TARGET_INCLUDE_DEBUG_BUILD := false
USE_DEX2OAT_DEBUG := false
WITH_DEXPREOPT := true
DEX_PREOPT_DEFAULT := generate-vdex-and-image
WITH_DEXPREOPT_DEBUG_INFO := false

# Display
# ACK 7.3: mainline drm_hwcomposer (AIDL composer3 V5) + minigbm AIDL
# allocator/V5 mapper. The QTI SDM composer, QTI mapper/gralloc, QTI allocator
# and QTI memtrack packages are removed because they require downstream SDE
# DRM, KGSL and ION which are not present in Linux 7.3.
$(call inherit-product, device/xiaomi/nabu_ack73/display/display.mk)

# Display: S110-A22 prebuilt S96 warn-once drm_hwcomposer service payload.
# Installed in a unique /vendor/bin/drm_hwcomposer_s96 directory; init
# post-fs-data bind-mounts that directory over the composer APEX bin/hw dir.
PRODUCT_PACKAGES += \
    drm_hwcomposer_s96_nabu

# Display: S110-Mesa prebuilt S96 HWUI wide-gamut FP16 libEGL_mesa.so override
# (installed as *_nabu in lib64/egl; init post-fs bind-mounts over stock EGL).
PRODUCT_PACKAGES += \
    libEGL_mesa_nabu

# Display: S113-Mesa prebuilt Turnip Vulkan HAL with 64 KiB VM_BIND IOVA
# alignment (installed as *_nabu in lib64/hw; init post-fs bind-mounts over
# stock vulkan.freedreno.so).
PRODUCT_PACKAGES += \
    vulkan.freedreno_nabu

# QTI display support libraries retained for remaining prebuilt consumers
# (libvulkan is the generic Vulkan loader). They install no services or VINTF
# fragments now that hwcomposer.qcom/gralloc.qcom are no longer built.
PRODUCT_PACKAGES += \
    libdisplayconfig.qti \
    libdisplayconfig.system.qti \
    libqdMetaData \
    libqdMetaData.system \
    libsdmcore \
    libsdmutils \
    libvulkan \
    vendor.display.config@1.5 \
    vendor.display.config@1.11.vendor \
    vendor.display.config@2.0 \
    vendor.display.config@2.0.vendor \
    vendor.qti.hardware.display.mapper@1.1.vendor \
    vendor.qti.hardware.display.mapper@2.0.vendor \
    vendor.qti.hardware.display.mapper@3.0.vendor \
    vendor.qti.hardware.display.mapper@4.0.vendor

# Display Settings
# mainline drm_hwcomposer reports no EDID for the internal DSI panel
# (physicalDisplayId=0, port=0), so provide a port-0 fallback display config
# to load the brightness/nits mapping required by auto-brightness.
PRODUCT_COPY_FILES += \
    $(LOCAL_PATH)/configs/display_settings.xml:$(TARGET_COPY_OUT_VENDOR)/etc/display_settings.xml \
    $(LOCAL_PATH)/configs/display_id_4630946480857061761.xml:$(TARGET_COPY_OUT_VENDOR)/etc/displayconfig/display_id_4630946480857061761.xml \
    $(LOCAL_PATH)/configs/display_id_4630946545580055169.xml:$(TARGET_COPY_OUT_VENDOR)/etc/displayconfig/display_id_4630946545580055169.xml \
    $(LOCAL_PATH)/configs/display_port_0.xml:$(TARGET_COPY_OUT_VENDOR)/etc/displayconfig/display_port_0.xml

# DRM
PRODUCT_PACKAGES += \
    android.hardware.drm@latest-service.clearkey

PRODUCT_PACKAGES += \
    android.hardware.drm@1.4.vendor \
    android.hardware.drm@1.3.vendor \
    libcrypto_shim \
    libcrypto_shim.vendor

# Face unlock
TARGET_FACE_UNLOCK_SUPPORTED := true

# F2FS utilities
PRODUCT_PACKAGES += \
    sg_write_buffer \
    f2fs_io \
    check_f2fs

# Freeform Multiwindow
PRODUCT_COPY_FILES += \
    frameworks/native/data/etc/android.software.freeform_window_management.xml:$(TARGET_COPY_OUT_VENDOR)/etc/permissions/android.software.freeform_window_management.xml

# Gatekeeper
PRODUCT_PACKAGES += \
    android.hardware.gatekeeper@1.0.vendor

# Health
PRODUCT_PACKAGES += \
    android.hardware.health-service.qti \
    android.hardware.health-service.qti_recovery \
    android.hardware.health@2.1.vendor

# HIDL
PRODUCT_PACKAGES += \
    android.hidl.base@1.0 \
    android.hidl.base@1.0.vendor \
    libhidltransport.vendor \
    libhwbinder.vendor

# ION
$(call soong_config_set_bool,libion,legacy_impl,true)

# IPACM / tetheroffload offload HAL intentionally not installed on ACK 7.3.
# nabu is APQ (no modem) and the 7.3 kernel has CONFIG_QCOM_IPA=n with no IPA
# platform device; /dev/ipa is only the 1-byte regular file written by the
# stock ipa_fws.rc. ipacm has no IPA data path to program, and its
# android.hardware.tetheroffload.{config@1.0,control@1.1} registration is
# rejected by VINTF because manifest-nabu-ack73.xml (correctly) does not
# declare HALs that no working IPA hardware can provide. Keep tethering on
# the framework/netd software forwarding path and do not advertise the HAL.

# Kernel
PRODUCT_OTA_ENFORCE_VINTF_KERNEL_REQUIREMENTS := false
PRODUCT_SET_DEBUGFS_RESTRICTIONS := true

# Keylayout
PRODUCT_PACKAGES += \
    sm8150-tavil-snd-card_Button_Jack.kl

# Keymaster
PRODUCT_PACKAGES += \
    android.hardware.keymaster@4.1.vendor

# Lights
PRODUCT_PACKAGES += \
    android.hardware.light-service.lineage

# Media
PRODUCT_PACKAGES += \
    android.hardware.media.c2@1.0.vendor \
    android.hardware.media.c2@1.1.vendor \
    android.hardware.media.c2@1.2.vendor \
    libavservices_minijail \
    libavservices_minijail.vendor \
    libavservices_minijail_vendor \
    libcodec2_hidl@1.0.vendor \
    vendor.qti.hardware.capabilityconfigstore@1.0.vendor \
    libcodec2_vndk.vendor

# Media: SM8150 Iris VPU5 hardware codecs via external/v4l2_codec2
# (H.264/HEVC/VP9 decoders + H.264 encoder; software Codec2 stays as fallback).
PRODUCT_SOONG_NAMESPACES += \
    external/v4l2_codec2

PRODUCT_PACKAGES += \
    android.hardware.media.c2-service-v4l2 \
    libc2plugin_store

# Media: S108 prebuilt v4l2_codec2 override (S102-final v6 known-good libs;
# keeps S59/S60 fixes + S73/S75 patches independent of shared-tree state).
PRODUCT_PACKAGES += \
    libv4l2_codec2_common_nabu \
    libv4l2_codec2_components_nabu \
    libv4l2_codec2_v4l2_nabu

# Media Configs
PRODUCT_COPY_FILES += \
    $(LOCAL_PATH)/configs/media/media_codecs.xml:$(TARGET_COPY_OUT_VENDOR)/etc/media_codecs.xml \
    $(LOCAL_PATH)/configs/media/media_codecs_c2.xml:$(TARGET_COPY_OUT_VENDOR)/etc/media_codecs_c2.xml \
    $(LOCAL_PATH)/configs/media/media_codecs_performance_c2.xml:$(TARGET_COPY_OUT_VENDOR)/etc/media_codecs_performance_c2.xml \
    $(LOCAL_PATH)/configs/seccomp_policy/android.hardware.media.c2-extended-seccomp_policy:$(TARGET_COPY_OUT_VENDOR)/etc/seccomp_policy/android.hardware.media.c2-extended-seccomp_policy \
    $(LOCAL_PATH)/configs/media/media_profiles.xml:$(TARGET_COPY_OUT_VENDOR)/etc/media_profiles_V1_0.xml

# Net
PRODUCT_PACKAGES += \
    android.system.net.netd@1.1.vendor

# Neural networks
PRODUCT_PACKAGES += \
    android.hardware.neuralnetworks@1.3.vendor

# FastRPC: S101 mainline libcdsprpc override (replaces stock 4.14 ABI blob at runtime)
PRODUCT_PACKAGES += \
    libcdsprpc \
    libcdsprpc_nabu

# Overlays
DEVICE_PACKAGE_OVERLAYS += \
    $(LOCAL_PATH)/overlay \
    $(LOCAL_PATH)/overlay-lineage

PRODUCT_ENFORCE_RRO_TARGETS := *

# Partitions
PRODUCT_USE_DYNAMIC_PARTITIONS := true

# Power
PRODUCT_PACKAGES += \
    android.hardware.power-service.lineage-libperfmgr \
    libqti-perfd-client

PRODUCT_COPY_FILES += \
    $(LOCAL_PATH)/configs/powerhint.json:$(TARGET_COPY_OUT_VENDOR)/etc/powerhint.json \
    $(LOCAL_PATH)/configs/task_profiles.json:$(TARGET_COPY_OUT_VENDOR)/etc/task_profiles.json

PRODUCT_SOONG_NAMESPACES += \
    hardware/google/interfaces \
    hardware/google/pixel/power-libperfmgr \
    hardware/lineage/interfaces/power-libperfmgr \
    hardware/qcom-caf/common/libqti-perfd-client

# Protobuf
PRODUCT_PACKAGES += \
    libprotobuf-cpp-full-3.9.1-vendorcompat

# Public libraries
PRODUCT_COPY_FILES += \
    $(LOCAL_PATH)/configs/public.libraries.txt:$(TARGET_COPY_OUT_VENDOR)/etc/public.libraries.txt

# QPR3 missing libs
PRODUCT_PACKAGES += \
    libcurl.vendor \
    libjsoncpp.vendor \
    libsqlite.vendor \
    libpng.vendor

# QMI
PRODUCT_PACKAGES += \
    libjson \
    libprotobuf-cpp-lite-3.9.1-vendorcompat \
    libqti_vndfwk_detect \
    libqti_vndfwk_detect.vendor \
    libvndfwk_detect_jni.qti \
    libvndfwk_detect_jni.qti.vendor

# init
$(call soong_config_set,libinit,vendor_init_lib,//$(LOCAL_PATH):init_nabu)

# Recovery
$(call soong_config_set_bool,recovery,target_recovery_uses_qti_drm,true)

# Recovery touch firmware (nt36523_ts is loaded after display init in recovery)
PRODUCT_PACKAGES += \
    novatek_nt36523_fw_recovery

# Rootdir
PRODUCT_PACKAGES += \
    fstab.qcom \
    fstab.qcom.ramdisk \
    fstab.qcom.vendor_ramdisk

PRODUCT_PACKAGES += \
    init.class_main.sh \
    init.qcom.class_core.sh \
    init.qcom.early_boot.sh \
    init.qcom.post_boot.sh \
    init.qcom.sh \
    init.qcom.usb.sh \
    init.qti.chg_policy.sh \
    init.qti.dcvs.sh

PRODUCT_PACKAGES += \
    init.qcom.power.rc \
    init.qcom.rc \
    init.qcom.usb.rc \
    init.recovery.qcom.rc \
    init.target.rc \
    init.xiaomi.rc \
    ueventd.qcom.rc

# IRQ Tuning
PRODUCT_PACKAGES += \
    init.mi_perf.rc \
    init.mi_perf.sh

# Sensors
PRODUCT_PACKAGES += \
    android.hardware.sensors-service.nabu \
    ssc_probe \
    android.hardware.sensors@1.0-impl-xiaomi \
    android.hardware.sensors@1.0-service \
    android.frameworks.sensorservice@1.0.vendor

PRODUCT_PACKAGES += \
    libsensorndkbridge

# Soong namespaces
PRODUCT_SOONG_NAMESPACES += \
    $(LOCAL_PATH) \
    hardware/xiaomi

# Thermal
PRODUCT_PACKAGES += \
    android.hardware.thermal-service.nabu

# USB
PRODUCT_PACKAGES += \
    android.hardware.usb@1.3-service.nabu

# Vendor service manager
PRODUCT_PACKAGES += \
    vndservicemanager

# Wi-Fi
PRODUCT_PACKAGES += \
    android.hardware.wifi-service \
    hostapd \
    libwpa_client \
    libwifi-hal-ctrl \
    libwifi-hal-qcom \
    vendor.qti.hardware.wifi.hostapd@1.2.vendor \
    vendor.qti.hardware.wifi.supplicant@2.2.vendor \
    WifiOverlay \
    wpa_supplicant \
    wpa_supplicant.conf

# Wi-Fi: S110-A8 prebuilt S102-final mainline libwifi-hal.so override.
# Keep stock libwifi-hal target path and bind-mount the *_nabu library over it.
PRODUCT_PACKAGES += \
    libwifi-hal \
    libwifi-hal_nabu

PRODUCT_COPY_FILES += \
    $(LOCAL_PATH)/wifi/p2p_supplicant_overlay.conf:$(TARGET_COPY_OUT_VENDOR)/etc/wifi/p2p_supplicant_overlay.conf \
    $(LOCAL_PATH)/wifi/wpa_supplicant_overlay.conf:$(TARGET_COPY_OUT_VENDOR)/etc/wifi/wpa_supplicant_overlay.conf \
    $(LOCAL_PATH)/wifi/WCNSS_qcom_cfg.ini:$(TARGET_COPY_OUT_VENDOR)/etc/wifi/WCNSS_qcom_cfg.ini

# ACK 7.3 M3 modules/init skeleton
PRODUCT_PACKAGES += \
    com.android.hardware.audio
# AIDL audio effect HAL looks for audio_effects_config.xml in the APEX or
# vendor/etc; install the AOSP default AIDL effects config.
$(call inherit-product, hardware/interfaces/audio/aidl/default/audio_effects.mk)

PRODUCT_PACKAGES += \
    init.insmod.sh \
    init.insmod.watch.sh \
    init.insmod.qcom.cfg \
    init.insmod.touch.cfg \
    init.nabu-ack73.rc \
    init.s110-audio-override.rc \
    init.nabu.remoteproc.sh \
    init.nabu.dsp-boot.sh \
    init.nabu.debug.sh \
    nabu-rtc-set \
    hexagonrpcd \
    rmtfs \
    tqftpserv

# Inherit the proprietary files
# ACK 7.3 variant: filtered copy of vendor/xiaomi/nabu/nabu-vendor.mk
# (drops 22 stock 32-bit-only QTI audio/C2 modules, see file header).
$(call inherit-product, device/xiaomi/nabu_ack73/nabu-vendor-ack73.mk)

# Split GPU and display during ACK bring-up.
PRODUCT_COPY_FILES += device/xiaomi/nabu_ack73/modules/modules.options:$(TARGET_COPY_OUT_VENDOR)/lib/modules/modules.options

# NT36523 touch firmware (default fw01 / panel CSOT; 196608 bytes)
PRODUCT_COPY_FILES += \
    device/xiaomi/nabu_ack73/prebuilt/novatek_nt36523_fw.bin:$(TARGET_COPY_OUT_VENDOR)/firmware/novatek/novatek_nt36523_fw.bin

# Mainline 7.3 firmware: DSP/modem (SLPI/ADSP/CDSP/MPSS), WCN3990 Wi-Fi
# (ath10k) and WCN3991 Bluetooth (qca), plus wireless-regdb.
# Sources and SHA-256: prebuilt/firmware/README.md, prebuilt/firmware/SHA256SUMS.
PRODUCT_COPY_FILES += \
    $(LOCAL_PATH)/prebuilt/firmware/qcom/sm8150/xiaomi/nabu/adsp.b00:$(TARGET_COPY_OUT_VENDOR)/firmware/qcom/sm8150/xiaomi/nabu/adsp.b00 \
    $(LOCAL_PATH)/prebuilt/firmware/qcom/sm8150/xiaomi/nabu/adsp.b01:$(TARGET_COPY_OUT_VENDOR)/firmware/qcom/sm8150/xiaomi/nabu/adsp.b01 \
    $(LOCAL_PATH)/prebuilt/firmware/qcom/sm8150/xiaomi/nabu/adsp.b02:$(TARGET_COPY_OUT_VENDOR)/firmware/qcom/sm8150/xiaomi/nabu/adsp.b02 \
    $(LOCAL_PATH)/prebuilt/firmware/qcom/sm8150/xiaomi/nabu/adsp.b03:$(TARGET_COPY_OUT_VENDOR)/firmware/qcom/sm8150/xiaomi/nabu/adsp.b03 \
    $(LOCAL_PATH)/prebuilt/firmware/qcom/sm8150/xiaomi/nabu/adsp.b04:$(TARGET_COPY_OUT_VENDOR)/firmware/qcom/sm8150/xiaomi/nabu/adsp.b04 \
    $(LOCAL_PATH)/prebuilt/firmware/qcom/sm8150/xiaomi/nabu/adsp.b05:$(TARGET_COPY_OUT_VENDOR)/firmware/qcom/sm8150/xiaomi/nabu/adsp.b05 \
    $(LOCAL_PATH)/prebuilt/firmware/qcom/sm8150/xiaomi/nabu/adsp.b06:$(TARGET_COPY_OUT_VENDOR)/firmware/qcom/sm8150/xiaomi/nabu/adsp.b06 \
    $(LOCAL_PATH)/prebuilt/firmware/qcom/sm8150/xiaomi/nabu/adsp.b07:$(TARGET_COPY_OUT_VENDOR)/firmware/qcom/sm8150/xiaomi/nabu/adsp.b07 \
    $(LOCAL_PATH)/prebuilt/firmware/qcom/sm8150/xiaomi/nabu/adsp.b08:$(TARGET_COPY_OUT_VENDOR)/firmware/qcom/sm8150/xiaomi/nabu/adsp.b08 \
    $(LOCAL_PATH)/prebuilt/firmware/qcom/sm8150/xiaomi/nabu/adsp.b09:$(TARGET_COPY_OUT_VENDOR)/firmware/qcom/sm8150/xiaomi/nabu/adsp.b09 \
    $(LOCAL_PATH)/prebuilt/firmware/qcom/sm8150/xiaomi/nabu/adsp.b10:$(TARGET_COPY_OUT_VENDOR)/firmware/qcom/sm8150/xiaomi/nabu/adsp.b10 \
    $(LOCAL_PATH)/prebuilt/firmware/qcom/sm8150/xiaomi/nabu/adsp.b11:$(TARGET_COPY_OUT_VENDOR)/firmware/qcom/sm8150/xiaomi/nabu/adsp.b11 \
    $(LOCAL_PATH)/prebuilt/firmware/qcom/sm8150/xiaomi/nabu/adsp.b12:$(TARGET_COPY_OUT_VENDOR)/firmware/qcom/sm8150/xiaomi/nabu/adsp.b12 \
    $(LOCAL_PATH)/prebuilt/firmware/qcom/sm8150/xiaomi/nabu/adsp.b13:$(TARGET_COPY_OUT_VENDOR)/firmware/qcom/sm8150/xiaomi/nabu/adsp.b13 \
    $(LOCAL_PATH)/prebuilt/firmware/qcom/sm8150/xiaomi/nabu/adsp.mdt:$(TARGET_COPY_OUT_VENDOR)/firmware/qcom/sm8150/xiaomi/nabu/adsp.mdt \
    $(LOCAL_PATH)/prebuilt/firmware/qcom/sm8150/xiaomi/nabu/adspr.jsn:$(TARGET_COPY_OUT_VENDOR)/firmware/qcom/sm8150/xiaomi/nabu/adspr.jsn \
    $(LOCAL_PATH)/prebuilt/firmware/qcom/sm8150/xiaomi/nabu/adspua.jsn:$(TARGET_COPY_OUT_VENDOR)/firmware/qcom/sm8150/xiaomi/nabu/adspua.jsn \
    $(LOCAL_PATH)/prebuilt/firmware/qcom/sm8150/xiaomi/nabu/bdwlan.bin:$(TARGET_COPY_OUT_VENDOR)/firmware/qcom/sm8150/xiaomi/nabu/bdwlan.bin \
    $(LOCAL_PATH)/prebuilt/firmware/qcom/sm8150/xiaomi/nabu/cdsp.b00:$(TARGET_COPY_OUT_VENDOR)/firmware/qcom/sm8150/xiaomi/nabu/cdsp.b00 \
    $(LOCAL_PATH)/prebuilt/firmware/qcom/sm8150/xiaomi/nabu/cdsp.b01:$(TARGET_COPY_OUT_VENDOR)/firmware/qcom/sm8150/xiaomi/nabu/cdsp.b01 \
    $(LOCAL_PATH)/prebuilt/firmware/qcom/sm8150/xiaomi/nabu/cdsp.b02:$(TARGET_COPY_OUT_VENDOR)/firmware/qcom/sm8150/xiaomi/nabu/cdsp.b02 \
    $(LOCAL_PATH)/prebuilt/firmware/qcom/sm8150/xiaomi/nabu/cdsp.b03:$(TARGET_COPY_OUT_VENDOR)/firmware/qcom/sm8150/xiaomi/nabu/cdsp.b03 \
    $(LOCAL_PATH)/prebuilt/firmware/qcom/sm8150/xiaomi/nabu/cdsp.b04:$(TARGET_COPY_OUT_VENDOR)/firmware/qcom/sm8150/xiaomi/nabu/cdsp.b04 \
    $(LOCAL_PATH)/prebuilt/firmware/qcom/sm8150/xiaomi/nabu/cdsp.b05:$(TARGET_COPY_OUT_VENDOR)/firmware/qcom/sm8150/xiaomi/nabu/cdsp.b05 \
    $(LOCAL_PATH)/prebuilt/firmware/qcom/sm8150/xiaomi/nabu/cdsp.b06:$(TARGET_COPY_OUT_VENDOR)/firmware/qcom/sm8150/xiaomi/nabu/cdsp.b06 \
    $(LOCAL_PATH)/prebuilt/firmware/qcom/sm8150/xiaomi/nabu/cdsp.b08:$(TARGET_COPY_OUT_VENDOR)/firmware/qcom/sm8150/xiaomi/nabu/cdsp.b08 \
    $(LOCAL_PATH)/prebuilt/firmware/qcom/sm8150/xiaomi/nabu/cdsp.b10:$(TARGET_COPY_OUT_VENDOR)/firmware/qcom/sm8150/xiaomi/nabu/cdsp.b10 \
    $(LOCAL_PATH)/prebuilt/firmware/qcom/sm8150/xiaomi/nabu/cdsp.mdt:$(TARGET_COPY_OUT_VENDOR)/firmware/qcom/sm8150/xiaomi/nabu/cdsp.mdt \
    $(LOCAL_PATH)/prebuilt/firmware/qcom/sm8150/xiaomi/nabu/cdspr.jsn:$(TARGET_COPY_OUT_VENDOR)/firmware/qcom/sm8150/xiaomi/nabu/cdspr.jsn \
    $(LOCAL_PATH)/prebuilt/firmware/qcom/sm8150/xiaomi/nabu/modem.b00:$(TARGET_COPY_OUT_VENDOR)/firmware/qcom/sm8150/xiaomi/nabu/modem.b00 \
    $(LOCAL_PATH)/prebuilt/firmware/qcom/sm8150/xiaomi/nabu/modem.b01:$(TARGET_COPY_OUT_VENDOR)/firmware/qcom/sm8150/xiaomi/nabu/modem.b01 \
    $(LOCAL_PATH)/prebuilt/firmware/qcom/sm8150/xiaomi/nabu/modem.b02:$(TARGET_COPY_OUT_VENDOR)/firmware/qcom/sm8150/xiaomi/nabu/modem.b02 \
    $(LOCAL_PATH)/prebuilt/firmware/qcom/sm8150/xiaomi/nabu/modem.b03:$(TARGET_COPY_OUT_VENDOR)/firmware/qcom/sm8150/xiaomi/nabu/modem.b03 \
    $(LOCAL_PATH)/prebuilt/firmware/qcom/sm8150/xiaomi/nabu/modem.b04:$(TARGET_COPY_OUT_VENDOR)/firmware/qcom/sm8150/xiaomi/nabu/modem.b04 \
    $(LOCAL_PATH)/prebuilt/firmware/qcom/sm8150/xiaomi/nabu/modem.b05:$(TARGET_COPY_OUT_VENDOR)/firmware/qcom/sm8150/xiaomi/nabu/modem.b05 \
    $(LOCAL_PATH)/prebuilt/firmware/qcom/sm8150/xiaomi/nabu/modem.b06:$(TARGET_COPY_OUT_VENDOR)/firmware/qcom/sm8150/xiaomi/nabu/modem.b06 \
    $(LOCAL_PATH)/prebuilt/firmware/qcom/sm8150/xiaomi/nabu/modem.b07:$(TARGET_COPY_OUT_VENDOR)/firmware/qcom/sm8150/xiaomi/nabu/modem.b07 \
    $(LOCAL_PATH)/prebuilt/firmware/qcom/sm8150/xiaomi/nabu/modem.b08:$(TARGET_COPY_OUT_VENDOR)/firmware/qcom/sm8150/xiaomi/nabu/modem.b08 \
    $(LOCAL_PATH)/prebuilt/firmware/qcom/sm8150/xiaomi/nabu/modem.b09:$(TARGET_COPY_OUT_VENDOR)/firmware/qcom/sm8150/xiaomi/nabu/modem.b09 \
    $(LOCAL_PATH)/prebuilt/firmware/qcom/sm8150/xiaomi/nabu/modem.b10:$(TARGET_COPY_OUT_VENDOR)/firmware/qcom/sm8150/xiaomi/nabu/modem.b10 \
    $(LOCAL_PATH)/prebuilt/firmware/qcom/sm8150/xiaomi/nabu/modem.b12:$(TARGET_COPY_OUT_VENDOR)/firmware/qcom/sm8150/xiaomi/nabu/modem.b12 \
    $(LOCAL_PATH)/prebuilt/firmware/qcom/sm8150/xiaomi/nabu/modem.b13:$(TARGET_COPY_OUT_VENDOR)/firmware/qcom/sm8150/xiaomi/nabu/modem.b13 \
    $(LOCAL_PATH)/prebuilt/firmware/qcom/sm8150/xiaomi/nabu/modem.b14:$(TARGET_COPY_OUT_VENDOR)/firmware/qcom/sm8150/xiaomi/nabu/modem.b14 \
    $(LOCAL_PATH)/prebuilt/firmware/qcom/sm8150/xiaomi/nabu/modem.b16:$(TARGET_COPY_OUT_VENDOR)/firmware/qcom/sm8150/xiaomi/nabu/modem.b16 \
    $(LOCAL_PATH)/prebuilt/firmware/qcom/sm8150/xiaomi/nabu/modem.b17:$(TARGET_COPY_OUT_VENDOR)/firmware/qcom/sm8150/xiaomi/nabu/modem.b17 \
    $(LOCAL_PATH)/prebuilt/firmware/qcom/sm8150/xiaomi/nabu/modem.b18:$(TARGET_COPY_OUT_VENDOR)/firmware/qcom/sm8150/xiaomi/nabu/modem.b18 \
    $(LOCAL_PATH)/prebuilt/firmware/qcom/sm8150/xiaomi/nabu/modem.b19:$(TARGET_COPY_OUT_VENDOR)/firmware/qcom/sm8150/xiaomi/nabu/modem.b19 \
    $(LOCAL_PATH)/prebuilt/firmware/qcom/sm8150/xiaomi/nabu/modem.b20:$(TARGET_COPY_OUT_VENDOR)/firmware/qcom/sm8150/xiaomi/nabu/modem.b20 \
    $(LOCAL_PATH)/prebuilt/firmware/qcom/sm8150/xiaomi/nabu/modem.b21:$(TARGET_COPY_OUT_VENDOR)/firmware/qcom/sm8150/xiaomi/nabu/modem.b21 \
    $(LOCAL_PATH)/prebuilt/firmware/qcom/sm8150/xiaomi/nabu/modem.b22:$(TARGET_COPY_OUT_VENDOR)/firmware/qcom/sm8150/xiaomi/nabu/modem.b22 \
    $(LOCAL_PATH)/prebuilt/firmware/qcom/sm8150/xiaomi/nabu/modem.mdt:$(TARGET_COPY_OUT_VENDOR)/firmware/qcom/sm8150/xiaomi/nabu/modem.mdt \
    $(LOCAL_PATH)/prebuilt/firmware/qcom/sm8150/xiaomi/nabu/modemr.jsn:$(TARGET_COPY_OUT_VENDOR)/firmware/qcom/sm8150/xiaomi/nabu/modemr.jsn \
    $(LOCAL_PATH)/prebuilt/firmware/qcom/sm8150/xiaomi/nabu/modemuw.jsn:$(TARGET_COPY_OUT_VENDOR)/firmware/qcom/sm8150/xiaomi/nabu/modemuw.jsn \
    $(LOCAL_PATH)/prebuilt/firmware/qcom/sm8150/xiaomi/nabu/npu.b00:$(TARGET_COPY_OUT_VENDOR)/firmware/qcom/sm8150/xiaomi/nabu/npu.b00 \
    $(LOCAL_PATH)/prebuilt/firmware/qcom/sm8150/xiaomi/nabu/npu.b01:$(TARGET_COPY_OUT_VENDOR)/firmware/qcom/sm8150/xiaomi/nabu/npu.b01 \
    $(LOCAL_PATH)/prebuilt/firmware/qcom/sm8150/xiaomi/nabu/npu.b02:$(TARGET_COPY_OUT_VENDOR)/firmware/qcom/sm8150/xiaomi/nabu/npu.b02 \
    $(LOCAL_PATH)/prebuilt/firmware/qcom/sm8150/xiaomi/nabu/npu.b03:$(TARGET_COPY_OUT_VENDOR)/firmware/qcom/sm8150/xiaomi/nabu/npu.b03 \
    $(LOCAL_PATH)/prebuilt/firmware/qcom/sm8150/xiaomi/nabu/npu.b04:$(TARGET_COPY_OUT_VENDOR)/firmware/qcom/sm8150/xiaomi/nabu/npu.b04 \
    $(LOCAL_PATH)/prebuilt/firmware/qcom/sm8150/xiaomi/nabu/npu.mdt:$(TARGET_COPY_OUT_VENDOR)/firmware/qcom/sm8150/xiaomi/nabu/npu.mdt \
    $(LOCAL_PATH)/prebuilt/firmware/qcom/sm8150/xiaomi/nabu/slpi_nb.b00:$(TARGET_COPY_OUT_VENDOR)/firmware/qcom/sm8150/xiaomi/nabu/slpi_nb.b00 \
    $(LOCAL_PATH)/prebuilt/firmware/qcom/sm8150/xiaomi/nabu/slpi_nb.b01:$(TARGET_COPY_OUT_VENDOR)/firmware/qcom/sm8150/xiaomi/nabu/slpi_nb.b01 \
    $(LOCAL_PATH)/prebuilt/firmware/qcom/sm8150/xiaomi/nabu/slpi_nb.b02:$(TARGET_COPY_OUT_VENDOR)/firmware/qcom/sm8150/xiaomi/nabu/slpi_nb.b02 \
    $(LOCAL_PATH)/prebuilt/firmware/qcom/sm8150/xiaomi/nabu/slpi_nb.b03:$(TARGET_COPY_OUT_VENDOR)/firmware/qcom/sm8150/xiaomi/nabu/slpi_nb.b03 \
    $(LOCAL_PATH)/prebuilt/firmware/qcom/sm8150/xiaomi/nabu/slpi_nb.b04:$(TARGET_COPY_OUT_VENDOR)/firmware/qcom/sm8150/xiaomi/nabu/slpi_nb.b04 \
    $(LOCAL_PATH)/prebuilt/firmware/qcom/sm8150/xiaomi/nabu/slpi_nb.b05:$(TARGET_COPY_OUT_VENDOR)/firmware/qcom/sm8150/xiaomi/nabu/slpi_nb.b05 \
    $(LOCAL_PATH)/prebuilt/firmware/qcom/sm8150/xiaomi/nabu/slpi_nb.b06:$(TARGET_COPY_OUT_VENDOR)/firmware/qcom/sm8150/xiaomi/nabu/slpi_nb.b06 \
    $(LOCAL_PATH)/prebuilt/firmware/qcom/sm8150/xiaomi/nabu/slpi_nb.b07:$(TARGET_COPY_OUT_VENDOR)/firmware/qcom/sm8150/xiaomi/nabu/slpi_nb.b07 \
    $(LOCAL_PATH)/prebuilt/firmware/qcom/sm8150/xiaomi/nabu/slpi_nb.b08:$(TARGET_COPY_OUT_VENDOR)/firmware/qcom/sm8150/xiaomi/nabu/slpi_nb.b08 \
    $(LOCAL_PATH)/prebuilt/firmware/qcom/sm8150/xiaomi/nabu/slpi_nb.b09:$(TARGET_COPY_OUT_VENDOR)/firmware/qcom/sm8150/xiaomi/nabu/slpi_nb.b09 \
    $(LOCAL_PATH)/prebuilt/firmware/qcom/sm8150/xiaomi/nabu/slpi_nb.b10:$(TARGET_COPY_OUT_VENDOR)/firmware/qcom/sm8150/xiaomi/nabu/slpi_nb.b10 \
    $(LOCAL_PATH)/prebuilt/firmware/qcom/sm8150/xiaomi/nabu/slpi_nb.b11:$(TARGET_COPY_OUT_VENDOR)/firmware/qcom/sm8150/xiaomi/nabu/slpi_nb.b11 \
    $(LOCAL_PATH)/prebuilt/firmware/qcom/sm8150/xiaomi/nabu/slpi_nb.b12:$(TARGET_COPY_OUT_VENDOR)/firmware/qcom/sm8150/xiaomi/nabu/slpi_nb.b12 \
    $(LOCAL_PATH)/prebuilt/firmware/qcom/sm8150/xiaomi/nabu/slpi_nb.b13:$(TARGET_COPY_OUT_VENDOR)/firmware/qcom/sm8150/xiaomi/nabu/slpi_nb.b13 \
    $(LOCAL_PATH)/prebuilt/firmware/qcom/sm8150/xiaomi/nabu/slpi_nb.b14:$(TARGET_COPY_OUT_VENDOR)/firmware/qcom/sm8150/xiaomi/nabu/slpi_nb.b14 \
    $(LOCAL_PATH)/prebuilt/firmware/qcom/sm8150/xiaomi/nabu/slpi_nb.b15:$(TARGET_COPY_OUT_VENDOR)/firmware/qcom/sm8150/xiaomi/nabu/slpi_nb.b15 \
    $(LOCAL_PATH)/prebuilt/firmware/qcom/sm8150/xiaomi/nabu/slpi_nb.b16:$(TARGET_COPY_OUT_VENDOR)/firmware/qcom/sm8150/xiaomi/nabu/slpi_nb.b16 \
    $(LOCAL_PATH)/prebuilt/firmware/qcom/sm8150/xiaomi/nabu/slpi_nb.b17:$(TARGET_COPY_OUT_VENDOR)/firmware/qcom/sm8150/xiaomi/nabu/slpi_nb.b17 \
    $(LOCAL_PATH)/prebuilt/firmware/qcom/sm8150/xiaomi/nabu/slpi_nb.b18:$(TARGET_COPY_OUT_VENDOR)/firmware/qcom/sm8150/xiaomi/nabu/slpi_nb.b18 \
    $(LOCAL_PATH)/prebuilt/firmware/qcom/sm8150/xiaomi/nabu/slpi_nb.b19:$(TARGET_COPY_OUT_VENDOR)/firmware/qcom/sm8150/xiaomi/nabu/slpi_nb.b19 \
    $(LOCAL_PATH)/prebuilt/firmware/qcom/sm8150/xiaomi/nabu/slpi_nb.b20:$(TARGET_COPY_OUT_VENDOR)/firmware/qcom/sm8150/xiaomi/nabu/slpi_nb.b20 \
    $(LOCAL_PATH)/prebuilt/firmware/qcom/sm8150/xiaomi/nabu/slpi_nb.mdt:$(TARGET_COPY_OUT_VENDOR)/firmware/qcom/sm8150/xiaomi/nabu/slpi_nb.mdt \
    $(LOCAL_PATH)/prebuilt/firmware/qcom/sm8150/xiaomi/nabu/slpir.jsn:$(TARGET_COPY_OUT_VENDOR)/firmware/qcom/sm8150/xiaomi/nabu/slpir.jsn \
    $(LOCAL_PATH)/prebuilt/firmware/qcom/sm8150/xiaomi/nabu/slpius.jsn:$(TARGET_COPY_OUT_VENDOR)/firmware/qcom/sm8150/xiaomi/nabu/slpius.jsn \
    $(LOCAL_PATH)/prebuilt/firmware/qcom/sm8150/xiaomi/nabu/venus.b00:$(TARGET_COPY_OUT_VENDOR)/firmware/qcom/sm8150/xiaomi/nabu/venus.b00 \
    $(LOCAL_PATH)/prebuilt/firmware/qcom/sm8150/xiaomi/nabu/venus.b01:$(TARGET_COPY_OUT_VENDOR)/firmware/qcom/sm8150/xiaomi/nabu/venus.b01 \
    $(LOCAL_PATH)/prebuilt/firmware/qcom/sm8150/xiaomi/nabu/venus.b02:$(TARGET_COPY_OUT_VENDOR)/firmware/qcom/sm8150/xiaomi/nabu/venus.b02 \
    $(LOCAL_PATH)/prebuilt/firmware/qcom/sm8150/xiaomi/nabu/venus.b03:$(TARGET_COPY_OUT_VENDOR)/firmware/qcom/sm8150/xiaomi/nabu/venus.b03 \
    $(LOCAL_PATH)/prebuilt/firmware/qcom/sm8150/xiaomi/nabu/venus.b04:$(TARGET_COPY_OUT_VENDOR)/firmware/qcom/sm8150/xiaomi/nabu/venus.b04 \
    $(LOCAL_PATH)/prebuilt/firmware/qcom/sm8150/xiaomi/nabu/venus.mdt:$(TARGET_COPY_OUT_VENDOR)/firmware/qcom/sm8150/xiaomi/nabu/venus.mdt \
    $(LOCAL_PATH)/prebuilt/firmware/qcom/sm8150/xiaomi/nabu/wlanmdsp.mbn:$(TARGET_COPY_OUT_VENDOR)/firmware/qcom/sm8150/xiaomi/nabu/wlanmdsp.mbn \
    $(LOCAL_PATH)/prebuilt/firmware/ath10k/WCN3990/hw1.0/firmware-5.bin:$(TARGET_COPY_OUT_VENDOR)/firmware/ath10k/WCN3990/hw1.0/firmware-5.bin \
    $(LOCAL_PATH)/prebuilt/firmware/ath10k/WCN3990/hw1.0/board-2.bin:$(TARGET_COPY_OUT_VENDOR)/firmware/ath10k/WCN3990/hw1.0/board-2.bin \
    $(LOCAL_PATH)/prebuilt/firmware/qca/crbtfw32.tlv:$(TARGET_COPY_OUT_VENDOR)/firmware/qca/crbtfw32.tlv \
    $(LOCAL_PATH)/prebuilt/firmware/qca/crnv32.bin:$(TARGET_COPY_OUT_VENDOR)/firmware/qca/crnv32.bin \
    $(LOCAL_PATH)/prebuilt/firmware/qca/crnv32u.bin:$(TARGET_COPY_OUT_VENDOR)/firmware/qca/crnv32u.bin \
    $(LOCAL_PATH)/prebuilt/firmware/regulatory.db:$(TARGET_COPY_OUT_VENDOR)/firmware/regulatory.db \
    $(LOCAL_PATH)/prebuilt/firmware/regulatory.db.p7s:$(TARGET_COPY_OUT_VENDOR)/firmware/regulatory.db.p7s

# CS35L41 speaker protection DSP firmware for the mainline wm_adsp loader.
# wm_adsp lowercases the amp sound-name-prefix into the firmware filename.
PRODUCT_COPY_FILES += \
    $(LOCAL_PATH)/prebuilt/firmware/cirrus/cs35l41-dsp1-spk-prot-br.wmfw:$(TARGET_COPY_OUT_VENDOR)/firmware/cirrus/cs35l41-dsp1-spk-prot-br.wmfw \
    $(LOCAL_PATH)/prebuilt/firmware/cirrus/cs35l41-dsp1-spk-prot-br.bin:$(TARGET_COPY_OUT_VENDOR)/firmware/cirrus/cs35l41-dsp1-spk-prot-br.bin \
    $(LOCAL_PATH)/prebuilt/firmware/cirrus/cs35l41-dsp1-spk-prot-tr.wmfw:$(TARGET_COPY_OUT_VENDOR)/firmware/cirrus/cs35l41-dsp1-spk-prot-tr.wmfw \
    $(LOCAL_PATH)/prebuilt/firmware/cirrus/cs35l41-dsp1-spk-prot-tr.bin:$(TARGET_COPY_OUT_VENDOR)/firmware/cirrus/cs35l41-dsp1-spk-prot-tr.bin \
    $(LOCAL_PATH)/prebuilt/firmware/cirrus/cs35l41-dsp1-spk-prot-bl.wmfw:$(TARGET_COPY_OUT_VENDOR)/firmware/cirrus/cs35l41-dsp1-spk-prot-bl.wmfw \
    $(LOCAL_PATH)/prebuilt/firmware/cirrus/cs35l41-dsp1-spk-prot-bl.bin:$(TARGET_COPY_OUT_VENDOR)/firmware/cirrus/cs35l41-dsp1-spk-prot-bl.bin \
    $(LOCAL_PATH)/prebuilt/firmware/cirrus/cs35l41-dsp1-spk-prot-tl.wmfw:$(TARGET_COPY_OUT_VENDOR)/firmware/cirrus/cs35l41-dsp1-spk-prot-tl.wmfw \
    $(LOCAL_PATH)/prebuilt/firmware/cirrus/cs35l41-dsp1-spk-prot-tl.bin:$(TARGET_COPY_OUT_VENDOR)/firmware/cirrus/cs35l41-dsp1-spk-prot-tl.bin


# GPU stack: Mesa Freedreno EGL/GLES + Turnip Vulkan (mainline msm/A640).
$(call inherit-product, device/xiaomi/nabu_ack73/gpu/gpu.mk)

# Hardware TEE vendor. Requires matching QSEECOM boot.
PRODUCT_PACKAGES += nabu-tee
