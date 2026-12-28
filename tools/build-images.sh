#!/usr/bin/env bash
# Build the nabu_ack73 fastboot images and a KernelSU-patched boot image.
#
# This is the three-repo reproduction entry point:
#   - device/xiaomi/nabu_ack73 (this repo)
#   - vendor/xiaomi/nabu (crdroid-gitlab 17.0, pinned commit)
#   - kernel/xiaomi/nabu-7.3 (integrated ACK 7.3 kernel, pinned commit)
# on top of a complete crDroid/A17 tree.
#
# Requirements:
#   - kernel/xiaomi/nabu-7.3 points at the integrated kernel tree
#   - fastrpc/libcdsprpc.so is present (tracked in this repo)
#   - host meson >= 1.4 (MESA3D_MESON, or meson in PATH, or
#     ~/nabu-ack73/tools/meson/meson)
set -euo pipefail

SCRIPT_DIR="$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")" && pwd)"
DEVICE_DIR="$(cd -- "$SCRIPT_DIR/.." && pwd)"
BASE="${BASE:-$(cd -- "$DEVICE_DIR/../../.." && pwd)}"
OUT="${OUT:-$BASE/out/target/product/nabu_ack73}"
LOGDIR="${LOGDIR:-$HOME/nabu-ack73/ack73-work/integrated/build-logs}"
DIST="${DIST:-$LOGDIR/s107-dist}"
JOBS="${JOBS:-4}"
TARGETS="${TARGETS:-bootimage vendorbootimage vendorimage odmimage}"

[ -d "$DEVICE_DIR" ] || exit 1
[ -f "$DEVICE_DIR/fastrpc/libcdsprpc.so" ] || {
    echo "missing $DEVICE_DIR/fastrpc/libcdsprpc.so" >&2
    exit 1
}
if [ ! -e "$BASE/kernel/xiaomi/nabu-7.3" ]; then
    echo "missing kernel symlink: $BASE/kernel/xiaomi/nabu-7.3" >&2
    echo "Create it with: ln -s /path/to/integrated/kernel $BASE/kernel/xiaomi/nabu-7.3" >&2
    exit 1
fi
if [ ! -d "$BASE/kernel/xiaomi/nabu-7.3/arch/arm64" ]; then
    echo "kernel/xiaomi/nabu-7.3 is not a kernel tree" >&2
    exit 1
fi

MESON="${MESA3D_MESON:-}"
if [ -z "$MESON" ]; then
    if [ -x "$HOME/nabu-ack73/tools/meson/meson" ]; then
        MESON="$HOME/nabu-ack73/tools/meson/meson"
    elif command -v meson >/dev/null 2>&1; then
        MESON="$(command -v meson)"
    fi
fi
if [ -z "$MESON" ] || [ ! -x "$MESON" ]; then
    echo "host meson >= 1.4 not found; install meson or set MESA3D_MESON" >&2
    exit 1
fi
python3 - "$MESON" <<'PY'
import re, subprocess, sys
out = subprocess.check_output([sys.argv[1], "--version"], text=True)
m = re.match(r"(\d+)\.(\d+)", out.strip())
if not m or (int(m.group(1)), int(m.group(2))) < (1, 4):
    raise SystemExit(f"meson >= 1.4 required, got {out.strip()}")
PY
export MESA3D_MESON="$MESON"
export PATH="$(dirname "$MESON"):$PATH"
export USE_CCACHE=1 CCACHE_EXEC="${CCACHE_EXEC:-/usr/bin/ccache}" LC_ALL=C

mkdir -p "$LOGDIR"
LOG="$LOGDIR/repro-build.log"
STATUS="$LOGDIR/repro-build.status"
exec 9>"$LOGDIR/graphics.lock"
flock -n 9 || { echo "build lock busy" >&2; exit 2; }

cd "$BASE"
{
    echo "=== START $(date -Is) host=$(hostname) ==="
    echo "=== kernel HEAD $(git -C "$BASE/kernel/xiaomi/nabu-7.3" rev-parse HEAD) ==="
    echo "=== device HEAD $(git -C "$DEVICE_DIR" rev-parse HEAD) ==="
    echo "=== vendor HEAD $(git -C "$BASE/vendor/xiaomi/nabu" rev-parse HEAD) ==="
    echo "=== meson $("$MESON" --version) ==="
} > "$LOG" 2>&1
source build/envsetup.sh >> "$LOG" 2>&1
lunch lineage_nabu_ack73-cp2a-userdebug >> "$LOG" 2>&1
{
    echo "=== COMMAND: m -j$JOBS $TARGETS ==="
} >> "$LOG" 2>&1
START=$(date +%s)
{ time m -j"$JOBS" $TARGETS; } >> "$LOG" 2>&1
rc=$?
END=$(date +%s)
echo "=== END $(date -Is) rc=$rc elapsed_seconds=$((END-START)) ===" >> "$LOG"
echo "$rc" > "$STATUS"
[ "$rc" -eq 0 ] || exit "$rc"

# Check the packed modules before publishing any images. Vendor-only
# rebuilds can silently drop the Nabu panel fix while retaining vermagic.
check_packed_dt2w() {
    local release
    release=$(cat "$OUT/obj/KERNEL_OBJ/include/config/kernel.release") || return 1
    [ -n "$release" ] || return 1
    "$DEVICE_DIR/tools/check-dt2w.sh" "$OUT/vendor.img" "$release"
}
check_packed_dt2w 2>&1 | tee -a "$LOG" || {
    echo 1 > "$STATUS"
    exit 1
}

"$DEVICE_DIR/tools/build-ksu-lkm.sh" >> "$LOG" 2>&1
mkdir -p "$DIST"
"$DEVICE_DIR/tools/patch-boot-kernelsu.sh" "$DIST" >> "$LOG" 2>&1
cp -f "$OUT/vendor_boot.img" "$OUT/vendor.img" "$OUT/odm.img" "$DIST/"
(cd "$DIST" && sha256sum boot-ksu-128.img vendor_boot.img vendor.img odm.img | tee SHA256SUMS)
echo "REPRO_BUILD_OK $DIST"
