#!/usr/bin/env bash
# Repack the built boot.img as a raw 128 MiB image and apply KernelSU's
# ksud boot-patch (init wrapper + init.real + kernelsu.ko + ksu_config).
#
# Usage:
#   tools/patch-boot-kernelsu.sh [out_dir]
# Env:
#   BOOT_IN   input boot.img (default: out/target/product/nabu_ack73/boot.img)
#   KO        kernelsu.ko (default: ~/nabu-ack73/ksu-lkm/kernelsu-nabu-$REL.ko)
#   KSUD      ksud binary (default: device tree prebuilt/kernelsu/ksud)
#   OUT_NAME  output filename (default: boot-ksu-128.img)
set -euo pipefail

SCRIPT_DIR="$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")" && pwd)"
DEVICE_DIR="$(cd -- "$SCRIPT_DIR/.." && pwd)"
BASE="${BASE:-$(cd -- "$DEVICE_DIR/../../.." && pwd)}"
OUT="${OUT:-$BASE/out/target/product/nabu_ack73}"
BIN="${BIN:-$BASE/out/host/linux-x86/bin}"
KOUT="${KOUT:-$OUT/obj/KERNEL_OBJ}"

OUT_DIR="${1:-$HOME/nabu-ack73/ack73-work/integrated/build-logs/s107-artifacts}"
BOOT_IN="${BOOT_IN:-$OUT/boot.img}"
REL="$(cat "$KOUT/include/config/kernel.release")"
KO="${KO:-$HOME/nabu-ack73/ksu-lkm/kernelsu-nabu-$REL.ko}"
KSUD="${KSUD:-$DEVICE_DIR/prebuilt/kernelsu/ksud}"
OUT_NAME="${OUT_NAME:-boot-ksu-128.img}"

for f in "$BOOT_IN" "$KO" "$KSUD" "$BIN/unpack_bootimg" "$BIN/mkbootimg"; do
    if [ ! -f "$f" ]; then
        echo "missing required file: $f" >&2
        exit 1
    fi
done

mkdir -p "$OUT_DIR"
cd "$OUT_DIR"
rm -rf unpack unpack-verify rdu boot-base.img boot-base-128.img "$OUT_NAME"

"$BIN/unpack_bootimg" --boot_img "$BOOT_IN" --out unpack > unpack.info
sha256sum unpack/kernel "$KO"

"$BIN/mkbootimg" --header_version 3 --os_version 17.0.0 --os_patch_level 2026-12 \
  --pagesize 4096 --kernel unpack/kernel --ramdisk unpack/ramdisk -o boot-base.img

python3 - <<'PY'
from pathlib import Path
b = bytearray(Path("boot-base.img").read_bytes())
if len(b) > 134217728:
    raise SystemExit("boot-base.img exceeds 128 MiB")
b.extend(b"\0" * (134217728 - len(b)))
Path("boot-base-128.img").write_bytes(b)
PY

"$KSUD" boot-patch -b boot-base-128.img -m "$KO" --kmi android18-7.3 --allow-shell \
  -o "$OUT_DIR" --out-name "$OUT_NAME" 2>&1 | tee ksud-boot-patch.log

test "$(stat -c%s "$OUT_NAME")" = 134217728
sha256sum "$OUT_NAME"

"$BIN/unpack_bootimg" --boot_img "$OUT_NAME" --out unpack-verify > unpack-verify.info
mkdir -p rdu
(cd rdu && gzip -dc ../unpack-verify/ramdisk | cpio -idmu --quiet 2>/dev/null || true)
ls -l rdu/init rdu/init.real rdu/kernelsu.ko rdu/ksu_config
test "$(sha256sum rdu/kernelsu.ko | cut -d' ' -f1)" = "$(sha256sum "$KO" | cut -d' ' -f1)"
test "$(cat rdu/ksu_config)" = allow_shell=1
echo "BOOT_KSU_OK $OUT_DIR/$OUT_NAME"
