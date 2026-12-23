#!/system/bin/sh
# Read-only module-loader diagnostics collector for nabu_ack73 (run manually
# from an authorized adb shell after boot; not packaged into the image).

printf '%s\n' '=== module loader properties ==='
for p in \
    vendor.all.modules.status \
    vendor.all.modules.ready \
    vendor.all.modules.done \
    vendor.all.modules.errors \
    vendor.nabu.touch.modules.status \
    vendor.nabu.touch.modules.ready \
    vendor.nabu.touch.modules.done \
    vendor.nabu.touch.modules.errors; do
    printf '%s=%s\n' "$p" "$(getprop "$p" 2>/dev/null)"
done

printf '%s\n' '=== init services / USB properties ==='
for p in \
    init.svc.insmod_sh \
    init.svc.insmod_watchdog \
    init.svc.insmod_touch_sh \
    init.svc.adbd \
    sys.usb.config \
    sys.usb.configfs \
    sys.usb.state \
    sys.usb.controller \
    sys.usb.ffs.ready \
    vendor.nabu.touch.enable; do
    printf '%s=%s\n' "$p" "$(getprop "$p" 2>/dev/null)"
done

printf '%s\n' '=== module loader kernel log lines ==='
dmesg 2>/dev/null | grep -E 'init\.insmod|modprobe|insmod|modules\.load|modules\.ready' | tail -n 300

printf '%s\n' '=== loaded module count ==='
if [ -r /vendor/lib/modules/modules.load ]; then
    printf 'modules.load entries: '
    wc -l < /vendor/lib/modules/modules.load 2>/dev/null
fi
if [ -r /proc/modules ]; then
    printf '/proc/modules entries: '
    wc -l < /proc/modules 2>/dev/null
fi

printf '%s\n' '=== pstore (best effort; may need root) ==='
ls -l /sys/fs/pstore 2>/dev/null
for f in /sys/fs/pstore/console-ramoops* /sys/fs/pstore/pmsg-ramoops*; do
    [ -r "$f" ] || continue
    printf '%s\n' "--- $f (tail) ---"
    tail -n 200 "$f" 2>/dev/null
done
