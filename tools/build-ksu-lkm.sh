#!/usr/bin/env bash
# Build a KernelSU v3.3.2 LKM matching the current integrated ACK 7.3 kernel.
#
# Adapted from reports/bringup/runtime/S7/S95-usb/build-ksu. The external
# module needs CONFIG_KSU=m for its Kbuild and a relaxed modpost because the
# KernelSU module references kernel symbols outside the exported set.
set -euo pipefail

SCRIPT_DIR="$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")" && pwd)"
DEVICE_DIR="$(cd -- "$SCRIPT_DIR/.." && pwd)"
BASE="${BASE:-$(cd -- "$DEVICE_DIR/../../.." && pwd)}"

KSRC="${KSRC:-$BASE/kernel/xiaomi/nabu-7.3}"
KOUT="${KOUT:-$BASE/out/target/product/nabu_ack73/obj/KERNEL_OBJ}"
KSU_SRC="${KSU_SRC:-$DEVICE_DIR/prebuilt/kernelsu/KernelSU-v3.3.2}"
KO_DIR="${KO_DIR:-$HOME/nabu-ack73/ksu-lkm}"

if [ ! -d "$KSU_SRC/kernel" ]; then
    echo "KernelSU kernel source not found: $KSU_SRC/kernel" >&2
    echo "Set KSU_SRC to a KernelSU v3.3.2 tree." >&2
    exit 1
fi
if [ ! -f "$KOUT/include/config/kernel.release" ]; then
    echo "Kernel build output missing: $KOUT/include/config/kernel.release" >&2
    exit 1
fi

REL="$(cat "$KOUT/include/config/kernel.release")"
mkdir -p "$KO_DIR"
D="$(mktemp -d "${TMPDIR:-/tmp}/build-ksu.XXXXXX")"
trap 'rm -rf "$D"' EXIT

export LC_ALL=C
export PATH="$BASE/prebuilts/kernel-build-tools/linux-x86/bin:$BASE/prebuilts/build-tools/linux-x86/bin:$BASE/prebuilts/clang/host/linux-x86/clang-r596125/bin:$BASE/prebuilts/rust-toolchain/linux-x86/1.93.1/bin:$BASE/prebuilts/clang-tools/linux-x86/bin:$PATH"
export ARCH=arm64 CC=clang LD=ld.lld LLVM=1 LLVM_IAS=1
export LD_LIBRARY_PATH="$BASE/prebuilts/clang/host/linux-x86/clang-r596125/lib64:${LD_LIBRARY_PATH:-}"

cp "$KSRC/scripts/mod/modpost.c" "$D/modpost.c.orig"
cp "$KOUT/scripts/mod/modpost" "$D/modpost.orig"
cp "$KOUT/.config" "$D/config.orig"
cp "$KOUT/include/config/auto.conf" "$D/auto.conf.orig"
cp "$KOUT/include/generated/autoconf.h" "$D/autoconf.h.orig"

restore() {
    cp "$D/modpost.c.orig" "$KSRC/scripts/mod/modpost.c"
    cp "$D/modpost.orig" "$KOUT/scripts/mod/modpost"
    cp "$D/config.orig" "$KOUT/.config"
    cp "$D/auto.conf.orig" "$KOUT/include/config/auto.conf"
    cp "$D/autoconf.h.orig" "$KOUT/include/generated/autoconf.h"
}
trap 'restore; rm -rf "$D"' EXIT

echo "CONFIG_KSU=m" >> "$KOUT/.config"
echo "CONFIG_KSU=m" >> "$KOUT/include/config/auto.conf"
echo "#define CONFIG_KSU_MODULE 1" >> "$KOUT/include/generated/autoconf.h"
touch "$KOUT/include/config/auto.conf" "$KOUT/include/generated/autoconf.h"

MODPOST="$KSRC/scripts/mod/modpost.c"
sed -i -E 's/^([[:space:]]*)check_exports\(mod\);/\1\/\/ check_exports(mod);/' "$MODPOST"
sed -i -E 's/^([[:space:]]*)s->module = exp->module;/\1\/\/ s->module = exp->module;/' "$MODPOST"
sed -i 's/^static void check_exports(/static void __attribute__((unused)) check_exports(/' "$MODPOST"
sed -i 's/__version_ext_names\\") =\\n/__version_ext_names\\") = \\"\\"\\n/' "$MODPOST"

cd "$KOUT"
clang -Wp,-MMD,scripts/mod/.modpost.o.d -Wall -Wmissing-prototypes -Wstrict-prototypes -O2 -fomit-frame-pointer -std=gnu11 \
  -I"$BASE/prebuilts/kernel-build-tools/linux-x86/include" -I "$KSRC/scripts/include" -Werror -I scripts/mod \
  -c -o scripts/mod/modpost.o "$KSRC/scripts/mod/modpost.c"
clang -Wl,-rpath,"$BASE/prebuilts/kernel-build-tools/linux-x86/lib64" -L "$BASE/prebuilts/kernel-build-tools/linux-x86/lib64" \
  -fuse-ld=lld --rtlib=compiler-rt -Wl,--fatal-warnings -o scripts/mod/modpost \
  scripts/mod/modpost.o scripts/mod/file2alias.o scripts/mod/sumversion.o scripts/mod/symsearch.o

cp -a "$KSU_SRC/kernel" "$D/kernel"
cp -a "$KSU_SRC/uapi" "$D/uapi"
cd "$D/kernel"
make KDIR="$KOUT" clean >/dev/null 2>&1 || true
rm -f check_symbol
make KDIR="$KOUT" -j8

cp kernelsu.ko "$KO_DIR/kernelsu-nabu-$REL.ko"
modinfo kernelsu.ko | head -20
sha256sum "$KO_DIR/kernelsu-nabu-$REL.ko"

restore
trap 'rm -rf "$D"' EXIT
echo "MODPOST_SRC $(sha256sum "$KSRC/scripts/mod/modpost.c")"
echo "MODPOST_BIN $(sha256sum "$KOUT/scripts/mod/modpost")"
echo "KSU_BUILD_OK $REL"
