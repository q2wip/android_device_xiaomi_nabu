#!/vendor/bin/sh
#
# Bounded-wait watchdog for vendor module loading (run from vendor early-init
# alongside init.insmod.sh). Waits up to <timeout-seconds> for
# <state-prefix>.done == 1. If the loader never reaches a terminal state, marks
# the state as timeout and sets done=1 so init's wait_for_prop always returns
# and the boot can proceed to USB/adbd diagnostics. Never sets ready=1.

log() {
    printf 'init.insmod.watch: %s\n' "$*"
}

if [ "$#" -ne 2 ]; then
    log "ERROR usage: $0 <state-prefix> <timeout-seconds>"
    exit 2
fi

prefix="$1"
limit="$2"

case "$prefix" in
    ''|*[!A-Za-z0-9._-]*)
        log "ERROR invalid state prefix='$prefix'"
        exit 2
        ;;
esac

case "$limit" in
    ''|*[!0-9]*|0)
        log "ERROR invalid timeout seconds='$limit'"
        exit 2
        ;;
esac

log "BEGIN prefix=$prefix timeout=${limit}s"

i=0
while [ "$i" -lt "$limit" ]; do
    if [ "$(getprop "${prefix}.done" 2>/dev/null)" = "1" ]; then
        log "loader completed before timeout prefix=$prefix status=$(getprop "${prefix}.status" 2>/dev/null)"
        exit 0
    fi
    sleep 1
    i=$((i + 1))
done

if [ "$(getprop "${prefix}.done" 2>/dev/null)" = "1" ]; then
    log "loader completed at deadline prefix=$prefix status=$(getprop "${prefix}.status" 2>/dev/null)"
    exit 0
fi

log "ERROR timeout after ${limit}s prefix=$prefix: setting status=timeout ready=0 done=1"
setprop "${prefix}.status" timeout
setprop "${prefix}.ready" 0
setprop "${prefix}.done" 1
exit 124
