# nabu_ack73 prebuilt firmware (ACK 7.3)

These files are installed to `/vendor/firmware/...` by `device.mk` so the
mainline 7.3 kernel (and tqftpserv, when added) can load them from the vendor
partition. The file layout matches the `firmware-name` properties in
`kernel/xiaomi/nabu-7.3` (`sm8150-xiaomi-nabu.dts` / `-iris.dtsi`) and the
paths requested by ath10k (WCN3990) and btqca (WCN3991).

## Provenance (static, not yet verified on device)

The 2026-12-19/21 device backups do not contain the `modem`, `bluetooth` or
`dsp` partitions, and the backed-up stock `super.img` vendor partition only has
audio/GPU/IPA firmware. The binaries below therefore come from established
Xiaomi Pad 5 (nabu) firmware packages / linux-firmware, pinned by hash. They
must be compared with the stock fastboot ROM (`NON-HLOS.bin`, `BTFM.bin`) or a
future read-only dump of `/dev/block/by-name/{modem,bluetooth}` before being
treated as production firmware.

- `qcom/sm8150/xiaomi/nabu/{adsp,cdsp,modem,venus,wlanmdsp}.mbn` and
  `modemuw.jsn`: https://github.com/map220v/nabu-firmware (`master`, commit
  `60bcc8485fe3b36861a4b18bfd87d4784f285716`, "Squash adsp, cdsp, modem and
  venus firmware"). Hashes of adsp/cdsp/modem/wlanmdsp/venus/zap match the
  independent package `linux-firmware-xiaomi-nabu-25.04.26-1-any.pkg.tar.xz`
  from https://github.com/rodriguezst/arch-repo/releases/download/aarch64/
  (sha256 `bef43c32029902bc4c3c1b7c7007c6e5d954fe673933087a836b5a41b567bac9` of the .pkg.tar.xz; package contents also ship the same
  files). The repository's `prepackaged-release` branch contains the original
  split stock files (`adsp.mdt`+`adsp.b00..`, etc.).
- `qcom/sm8150/xiaomi/nabu/slpi.mbn`: from the same `linux-firmware-xiaomi-nabu`
  package (`usr/lib/firmware/qcom/sm8150/xiaomi/nabu/slpi_nb.mbn`, ELF32
  QDSP6, 22 segments, 6,385,836 B). Renamed from `slpi_nb.mbn` to `slpi.mbn`
  only because `sm8150-xiaomi-nabu.dts` currently requests
  `qcom/sm8150/xiaomi/nabu/slpi.mbn`; content is byte-for-byte unchanged.
- `ath10k/WCN3990/hw1.0/{firmware-5.bin,board-2.bin}` and
  `qca/{crbtfw32.tlv,crnv32.bin,crnv32u.bin}`: copied unchanged from the local
  Debian/Ubuntu `linux-firmware` installation under
  `/home/qtx/mobian-build/rootfs/usr/lib/firmware/` (files dated 2025-04-25;
  identical copies exist in the other local rootfs trees). `crnv32.bin` and
  `crnv32u.bin` are both provided because btqca selects the `u` suffix for
  WCN3991.
- `regulatory.db`, `regulatory.db.p7s`: copied unchanged from
  `crd-a17/external/wireless-regdb/` (AOSP source tree).

## Deliberately not included / remaining firmware work

- `bdwlan.bin` (stock modem partition calibration) is not available statically;
  the generic `board-2.bin` entry (`qmi-board-id=ff`) is packaged for bring-up,
  but 5 GHz regulatory/calibration should be regenerated with
  `googlebook-nabu/scripts/wifi/board_country.py` from stock `bdwlan.bin` once
  it is read from the device/modem partition (read-only, never write persist).
- `/persist` (`wlan_mac.bin`, `.bt_nv.bin`) was not touched. Verify read-only
  after boot; QCA BT NVM is also supplied from `/vendor/firmware/qca/crnv32*.bin`.
- GPU `a640_zap.mdt/.b00..b02`, `a640_gmu.bin`, `a630_sqe.fw` already come from
  the stock vendor blobs via `nabu-vendor-ack73.mk`; only
  `firmware_class.path=/vendor/firmware` (already in `gpu/BoardConfigGpu.mk`)
  is needed for their direct lookups.

## S48 update: stock nabu firmware now packaged (2026-12-22)

During S47 runtime a root init helper performed a read-only copy of the stock
`/vendor/firmware_mnt` (modem partition) into `/data/local/tmp/stock-fw` on
the device. The device was running stock fingerprint
`Xiaomi/nabu_global/nabu:13/RKQ1.200826.002/V816.0.1.0.TKXMIXM`.

The stock split DSP images (`adsp`, `cdsp`, `modem`, `slpi_nb`, `venus`
`.mdt` + `.bXX`), `.jsn` protection-domain descriptors, stock `wlanmdsp.mbn`
and stock `bdwlan.bin` were then copied into this prebuilt tree and replaced
the earlier map220v/Arch squashed `.mbn` files. Byte comparison showed the
earlier squashed images (including `wlanmdsp.mbn`) differed from the stock
files for this device firmware version, so the stock files are now the
authoritative source. `SHA256SUMS` was regenerated for all 91 files under
this directory.

The WCN3990 `ath10k/WCN3990/hw1.0/{firmware-5.bin,board-2.bin}` and
`qca/{crbtfw32.tlv,crnv32*.bin}` files remain from linux-firmware and
`regulatory.db*` from AOSP wireless-regdb (unchanged; hashes in
`SHA256SUMS`). Stock `bdwlan.bin` is packaged for future board-2 conversion
but mainline ath10k still uses `ath10k/WCN3990/hw1.0/board-2.bin` for now.

## S101 update: NPU firmware (2026-12-26)

The six stock NPU split-firmware files (`npu.mdt`, `npu.b00`..`npu.b04`)
were read back read-only from device `2d3c290a`
(`/vendor/firmware_mnt/image/npu.*`, mode `0440 system:system`) into
`qcom/sm8150/xiaomi/nabu/` and are installed by `device.mk` so the mainline
qcom_pas/mdt loader can request `qcom/sm8150/xiaomi/nabu/npu.mdt`.
`npu.b04` is an empty file (0 bytes) matching the MDT program header. The
SHA-256 values are recorded in `SHA256SUMS` and match the S96 read-only audit.
The original firmware partition was not modified. Reproduce the staging with
`reports/bringup/runtime/S7/S101-npu-reuse/device/firmware/stage-npu-firmware.sh`.
