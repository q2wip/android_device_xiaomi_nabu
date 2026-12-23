# ACK 7.3 debug-only authenticated ADB bring-up for nabu_ack73.
#
# Enabled only for userdebug builds. Release (user) builds are untouched, and
# eng/WITH_ADB_INSECURE builds are excluded because vendor/lineage/config sets
# ro.adb.secure=0 for them, while this path must keep authenticated ADB.

ifneq (,$(filter userdebug,$(TARGET_BUILD_VARIANT)))
ifndef WITH_ADB_INSECURE

NABU_ACK73_DEBUG_PATH := device/xiaomi/nabu_ack73/debug

# NOTE: Do not set ro.boot.apex.early_adbd=true here. Android 17 defaults
# PRODUCT_COMPRESSED_APEX=true, so com.android.adbd is shipped as
# com.android.adbd.capex; apexd-bootstrap cannot decompress/mount compressed
# APEXes and fails with "Cannot directly mount compressed APEX", triggering
# reboot_on_failure (reboot,bootloader,bootstrap-apexd-failed). Leave adbd to
# be activated by normal apexd after /data is mounted.
# Preload only the authorized test-host public key at the target of the rootfs
# /adb_keys symlink (/product/etc/security/adb_keys). This works with empty
# /data and keeps ro.adb.secure=1, so ADB still requires key authentication.
PRODUCT_COPY_FILES += \
    $(NABU_ACK73_DEBUG_PATH)/adbkey.pub:$(TARGET_COPY_OUT_PRODUCT)/etc/security/adb_keys

endif
endif
