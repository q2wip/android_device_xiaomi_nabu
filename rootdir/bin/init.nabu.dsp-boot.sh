#!/vendor/bin/sh
# ACK 7.3 S47: prepare QMI/FastRPC userspace services, then start remoteprocs.
set -u

log() { printf 'init.nabu.dsp: %s\n' "$*"; }

# Runs as user system (group system) via the vendor.nabu-sensors-copy service.
# persist registry files are 0600 system:system, so root without SELinux
# dac_override cannot read them under Enforcing.
if [ "${1:-}" = "--copy-sensors" ]; then
    set -e
    ROOT=/data/vendor/hexagonrpcd-root
    mkdir -p "$ROOT/sensors/config" "$ROOT/sensors/registry"
    for f in /vendor/etc/sensors/config/*; do
        if [ -e "$f" ]; then cp -R "$f" "$ROOT/sensors/config/"; fi
    done
    cp /vendor/etc/sensors/sns_reg_config "$ROOT/sensors/sns_reg.conf"
    if [ -d /mnt/vendor/persist/sensors/registry ]; then
        for f in /mnt/vendor/persist/sensors/registry/*; do
            [ -e "$f" ] || continue
            cp -R "$f" "$ROOT/sensors/registry/"
        done
    fi
    mkdir -p "$ROOT/sensors/registry/registry"
    touch "$ROOT/sensors/registry/temp.json"
    touch "$ROOT/sensors/.copy.done"
    exit 0
fi

# rmtfs: read-only shadow view of modem EFS partitions (writes stay in RAM).
mkdir -p /data/vendor/rmtfs
for pair in modem_fs1:modemst1 modem_fs2:modemst2 modem_fsc:fsc modem_fsg:fsg; do
    dst="${pair%%:*}"
    src="${pair#*:}"
    if [ -e "/dev/block/by-name/$src" ]; then
        ln -sfn "/dev/block/by-name/$src" "/data/vendor/rmtfs/$dst"
    fi
done
chmod 700 /data/vendor/rmtfs

# tqftpserv persistent readwrite base
mkdir -p /data/vendor/tmp
chmod 771 /data/vendor/tmp

# hexagonrpcd served file tree. Never expose /persist: the sensor registry is
# a private writable copy under test userdata so SLPI cannot modify the
# original partition. HexagonFS maps /mnt/vendor/persist/sensors/registry to
# $ROOT/sensors/registry, so preserve the stock layout (registry/ subdir,
# sns_reg_version, temp.json) and refresh it every boot.
ROOT=/data/vendor/hexagonrpcd-root
mkdir -p "$ROOT/sensors" "$ROOT/socinfo" "$ROOT/dsp"
ln -sfn /vendor/dsp/sdsp "$ROOT/dsp/sdsp"
ln -sfn /vendor/etc/acdbdata "$ROOT/acdb"
rm -rf "$ROOT/sensors/config" "$ROOT/sensors/registry" "$ROOT/sensors/sns_reg.conf" "$ROOT/sensors/.copy.done"
# Source registry files are 0600 system:system; run the copy as uid/gid
# system via a one-shot service, then restore root ownership for hexagonrpcd.
chown -R system:system "$ROOT/sensors"
setprop ctl.start vendor.nabu-sensors-copy
i=0
while [ ! -f "$ROOT/sensors/.copy.done" ] && [ "$i" -lt 500 ]; do
    sleep 0.02
    i=$((i + 1))
done
if [ ! -f "$ROOT/sensors/.copy.done" ]; then
    log "warning: sensor registry copy timed out"
fi
rm -f "$ROOT/sensors/.copy.done"
chown -R root:root "$ROOT/sensors"
mkdir -p "$ROOT/sensors/registry/registry"
# The DSP opens temp.json for writing; pre-create it so the shadow tree can
# absorb registry updates without touching persist.
touch "$ROOT/sensors/registry/temp.json"
log "sensors config copied: $(ls -1 "$ROOT/sensors/config" 2>/dev/null | wc -l) files"
log "sensors registry copied: $(ls -1 "$ROOT/sensors/registry/registry" 2>/dev/null | wc -l) files"
if [ ! -f "$ROOT/.prepared" ]; then
    printf '339\n' > "$ROOT/socinfo/soc_id"
    printf '2.2\n' > "$ROOT/socinfo/revision"
    printf 'MTP\n' > "$ROOT/socinfo/hw_platform"
    printf 'Unknown\n' > "$ROOT/socinfo/hw_platform_subtype"
    printf '2\n' > "$ROOT/socinfo/platform_subtype"
    printf '0\n' > "$ROOT/socinfo/platform_subtype_id"
    printf '0\n' > "$ROOT/socinfo/platform_version"
    touch "$ROOT/.prepared"
fi
chmod -R a+rX "$ROOT"
chmod -R u+rwX "$ROOT/sensors/registry"

# Start QMI/TFTP services first and wait until init reports them running,
# then give them a moment to publish their QRTR services before ADSP boots.
setprop ctl.start vendor.rmtfs
setprop ctl.start vendor.tqftpserv
i=0
while [ "$i" -lt 100 ]; do
    if [ "$(getprop init.svc.vendor.rmtfs)" = "running" ] &&
       [ "$(getprop init.svc.vendor.tqftpserv)" = "running" ]; then
        break
    fi
    sleep 0.05
    i=$((i + 1))
done
sleep 1
mkdir -p /data/vendor/tmp/tqftpserv
chmod 0770 /data/vendor/tmp/tqftpserv

# SLPI first: the AIDL sensors HAL is declared in VINTF and waits for
# hexagonrpcd during boot, so bring the sensor DSP and its FastRPC reverse
# tunnel up before the slower ADSP/CDSP/modem boots.
/vendor/bin/init.nabu.remoteproc.sh slpi
i=0
while [ "$i" -lt 40 ]; do
    for r in /sys/class/remoteproc/remoteproc*; do
        if [ "$(cat "$r/name" 2>/dev/null)" = "slpi" ] && [ "$(cat "$r/state" 2>/dev/null)" = "running" ]; then
            i=99
            break
        fi
    done
    [ "$i" = "99" ] && break
    sleep 0.1
    i=$((i + 1))
done
setprop ctl.start vendor.hexagonrpcd-sdsp

# ADSP reads TFTP files on startup; start after tqftpserv is up.
/vendor/bin/init.nabu.remoteproc.sh adsp
/vendor/bin/init.nabu.remoteproc.sh cdsp

# MPSS last: uses rmtfs/tqftpserv and loads the WLAN PD firmware.
/vendor/bin/init.nabu.remoteproc.sh modem
sleep 1

for r in /sys/class/remoteproc/remoteproc*; do
    log "$r name=$(cat "$r/name" 2>/dev/null) state=$(cat "$r/state" 2>/dev/null)"
done
# Nabu ACK: use the X5 card and stable ALSA control names.
# USB audio can claim card0 first at boot, so locate the X5 card dynamically.
nabu_audio_routes() {
    local i=0
    local card=""
    while [ "$i" -lt 100 ]; do
        for idfile in /proc/asound/card*/id; do
            [ -e "$idfile" ] || continue
            if [ "$(cat "$idfile" 2>/dev/null)" = "X5" ]; then
                card="${idfile#/proc/asound/card}"
                card="${card%/id}"
                break
            fi
        done
        [ -n "$card" ] && break
        sleep 0.1
        i=$((i + 1))
    done
    [ -n "$card" ] || return 1
    log "X5 ALSA card=$card"
    local mix=/vendor/bin/tinymix
    "$mix" -D "$card" "QUAT_TDM_RX_0 Audio Mixer MultiMedia1" 1 &&
    "$mix" -D "$card" "AMIC MUX0" ADC1 &&
    "$mix" -D "$card" "AMIC MUX1" ADC3 &&
    "$mix" -D "$card" "ADC MUX0" AMIC &&
    "$mix" -D "$card" "ADC MUX1" AMIC &&
    "$mix" -D "$card" "CDC_IF TX0 MUX" DEC0 &&
    "$mix" -D "$card" "CDC_IF TX1 MUX" DEC1 &&
    "$mix" -D "$card" "AIF1_CAP Mixer SLIM TX0" 1 &&
    "$mix" -D "$card" "AIF1_CAP Mixer SLIM TX1" 1 &&
    "$mix" -D "$card" "MultiMedia1 Mixer SLIMBUS_0_TX" 1 || return 1
    # CS35L41: load Protection firmware preloaded, route playback through DSP1,
    # and enable DRE as in the stock speaker path.
    for amp in BR TR BL TL; do
        "$mix" -D "$card" "$amp DSP1 Firmware" Protection &&
        "$mix" -D "$card" "$amp DSP1 Preload Switch" 1 &&
        "$mix" -D "$card" "$amp DRE Switch" 1 &&
        "$mix" -D "$card" "$amp PCM Source" DSP || return 1
    done
    # Nabu 4.14 AMP PCM Gain = 18 on all four CS35L41s (0x6c04, bits 9:5).
    # Apply only after the protected DSP paths are configured. Keep digital unity.
    for amp in BR TR BL TL; do
        "$mix" -D "$card" "$amp Analog PCM Volume" 18 || {
            for reset_amp in BR TR BL TL; do
                "$mix" -D "$card" "$reset_amp Analog PCM Volume" 0
            done
            return 1
        }
    done
}

if nabu_audio_routes; then
    log "X5 speaker and dual AMIC routes ready"
else
    log "warning: X5 audio route setup failed"
fi

log "done"
