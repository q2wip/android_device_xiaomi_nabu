# S139 bootctl HAL BSG prebuilt override

Source: `hardware/qcom-caf/bootctrl` (AIDL boot control HAL + `libgptutils.qti`)
at shared-tree HEAD `2509267` plus temporary build-only changes:

1. `hardware/qcom-caf/bootctrl/gpt-utils/gpt-utils.cpp`:
   guard the `get_scsi_node_from_bootdevice()` call in
   `gpt_utils_set_xbl_boot_partition()` with
   `#ifndef _BSG_FRAMEWORK_KERNEL_HEADERS` (the BSG implementation of
   `set_boot_lun()` opens `/dev/ufs-bsg0` directly and ignores `sg_dev`).
2. Temporarily set `QTI_GPT_UTILS,USE_BSG_FRAMEWORK` to `true` in `device.mk`
   for the build (restored to `false` afterwards).

Built binaries (stripped, ELF aarch64):
- `android.hardware.boot-service.qti` -> `android.hardware.boot-service.qti_nabu`
  installed to `/vendor/bin/hw/`, bind-mounted over stock
  `/vendor/bin/hw/android.hardware.boot-service.qti` in `on post-fs`
  (`rootdir/etc/init.nabu-ack73.rc`) before `early_hal` starts.
- `android.hardware.boot-service.qti.recovery` -> copied over
  `$(TARGET_RECOVERY_ROOT_OUT)/system/bin/hw/android.hardware.boot-service.qti.recovery`
  by `BOARD_RECOVERY_IMAGE_PREPARE` (`BoardConfig.mk`) before vendor_boot packing.

Why: ACK 7.3 mainline UFS has `CONFIG_SCSI_UFS_BSG=y` (`/dev/ufs-bsg0`) but
no `CONFIG_CHR_DEV_SG` / `/dev/sg*`; the legacy path (`USE_BSG_FRAMEWORK=false`)
fails in `get_scsi_node_from_bootdevice()` (no `scsi_generic` sysfs dir) and
would use unsupported `UFS_IOCTL_QUERY` (0x5388). The BSG path uses
`SG_IO` on `/dev/ufs-bsg0`; SELinux already allows
`hal_bootctl vendor_bsg_device:chr_file rw_file_perms`.

Shared tree `hardware/qcom-caf/bootctrl` and `device.mk` flag are restored to
upstream/clean after building these binaries. Hashes are in `SHA256SUMS`.
