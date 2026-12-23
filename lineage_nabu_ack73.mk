# Copyright (C) 2023 The LineageOS Project
#
# Licensed under the Apache License, Version 2.0 (the "License");
# you may not use this file except in compliance with the License.
# You may obtain a copy of the License at
#
#      http://www.apache.org/licenses/LICENSE-2.0
#
# Unless required by applicable law or agreed to in writing, software
# distributed under the License is distributed on an "AS IS" BASIS,
# WITHOUT WARRANTIES OR CONDITIONS OF ANY KIND, either express or implied.
# See the License for the specific language governing permissions and
# limitations under the License.

# ACK 7.3 (Linux 7.3) isolated build variant for Xiaomi Pad 5 (nabu).
# Select explicitly with:
#   breakfast lineage_nabu_ack73
#   lunch lineage_nabu_ack73-userdebug
# The default lineage_nabu product keeps using device/xiaomi/nabu (4.14).

# Inherit some common LineageOS stuff.
$(call inherit-product, vendor/lineage/config/common_full_tablet_wifionly.mk)

# Inherit some common AOSP stuff.
$(call inherit-product, $(SRC_TARGET_DIR)/product/core_64_bit_only.mk)
$(call inherit-product, $(SRC_TARGET_DIR)/product/full_base.mk)

DEVICE_CODENAME := nabu

# Signing keys (Private).
ifneq ("$(wildcard vendor/harshit/product.mk)", "")
$(warning Dev keys were found and will be used.)
$(call inherit-product, vendor/harshit/product.mk)
endif

# Inherit device configuration for the nabu ACK 7.3 variant.
$(call inherit-product, device/xiaomi/nabu_ack73/device.mk)

# crDroid build flags
TARGET_DISABLE_MATLOG := true

# Unique PRODUCT_DEVICE isolates the BoardConfig directory and product out
# directory (out/target/product/nabu_ack73) from the default 4.14 nabu build.
# Userspace-visible product identity is kept as nabu via *_DEVICE/DeviceName.
PRODUCT_NAME := lineage_nabu_ack73
PRODUCT_DEVICE := nabu_ack73
PRODUCT_SYSTEM_NAME := $(DEVICE_CODENAME)
PRODUCT_SYSTEM_DEVICE := $(DEVICE_CODENAME)
PRODUCT_BRAND := Xiaomi
PRODUCT_MANUFACTURER := Xiaomi
PRODUCT_MODEL := Xiaomi Pad 5

PRODUCT_GMS_CLIENTID_BASE := android-xiaomi

PRODUCT_BUILD_PROP_OVERRIDES += \
    DeviceName=$(DEVICE_CODENAME) \
    DeviceProduct=$(DEVICE_CODENAME) \
    BuildDesc="nabu_global-user 13 RKQ1.200826.002 V816.0.1.0.TKXMIXM release-keys" \
    BuildFingerprint=Xiaomi/nabu_global/nabu:13/RKQ1.200826.002/V816.0.1.0.TKXMIXM:user/release-keys
