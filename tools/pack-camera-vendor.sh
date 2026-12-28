#!/bin/bash
# Build the camera-fixed vendor image from the matching nabu_ack73 EROFS image.
set -euo pipefail
device=$(cd "$(dirname "$0")/.." && pwd)
base=$(cd "$device/../../.." && pwd)
input=$(realpath "${1:?input vendor.img required}")
output=$(realpath -m "${2:?output image required}")
[[ $input != "$output" && -f $input ]] || exit 2
cd "$base"
export PATH="$base/out/host/linux-x86/bin:$PATH"
product=${OUT:-out/target/product/nabu_ack73}
prebuilt="$device/prebuilt/minigbm"
(cd "$prebuilt" && sha256sum -c SHA256SUMS)
tmp=$(mktemp -d "$(dirname "$output")/.camera-XXXXXXXX")
trap 'rm -rf -- "$tmp"' EXIT
fsck.erofs --extract="$tmp/vendor" --no-preserve "$input"
lib=lib64/libminigbm_gralloc.so
echo "22e36840da15d7b6a3c7dcffe947fe805000ab383ba318321cf73a4088a856ff  $tmp/vendor/$lib" | sha256sum -c
cp -p "$prebuilt/libminigbm_gralloc.so" "$tmp/vendor/$lib"
build_image "$tmp/vendor" "$product/obj/PACKAGING/vendor_intermediates/vendor_image_info.txt" "$tmp/vendor.img" "$product/system"
avbtool verify_image --image "$tmp/vendor.img"
fsck.erofs --extract="$tmp/check" --no-preserve "$tmp/vendor.img"
diff -qr --no-dereference "$tmp/vendor" "$tmp/check"
mv "$tmp/vendor.img" "$output"
sha256sum "$output"
