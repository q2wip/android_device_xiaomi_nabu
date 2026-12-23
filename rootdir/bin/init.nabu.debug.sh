#!/vendor/bin/sh
# ACK 7.3 S47: read-only capture of stock firmware metadata for provenance checks.
set -u
OUT=/data/local/tmp/stock-fw
mkdir -p "$OUT"

{
    echo "=== date"
    date
    echo "=== rtc"
    cat /sys/class/rtc/rtc0/since_epoch 2>&1
    cat /sys/class/rtc/rtc0/date 2>&1
    echo "=== fw_mnt listing"
    ls -laR /vendor/firmware_mnt 2>&1
} > "$OUT/listing.txt" 2>&1

find /vendor/firmware_mnt -maxdepth 4 -type f -exec sha256sum {} + \
    > "$OUT/sha256sums.txt" 2>"$OUT/sha256sums.err" || true

find /vendor/firmware_mnt/image -maxdepth 1 -type f \( \
    -name 'adsp*' -o -name 'cdsp*' -o -name 'slpi*' -o -name 'modem*' -o \
    -name 'wlanmdsp*' -o -name 'bdwlan*' -o -name 'venus*' -o -name 'modemuw*' \
\) -exec cp -a {} "$OUT/" \; 2>"$OUT/copy.err" || true

if [ -d /vendor/firmware_mnt/image/wlan ]; then
    cp -a /vendor/firmware_mnt/image/wlan "$OUT/wlan" 2>>"$OUT/copy.err" || true
fi

chmod -R a+rX "$OUT"
chown -R 2000:2000 "$OUT" 2>/dev/null || true
echo "init.nabu.debug: done" > /dev/kmsg 2>/dev/null || true
