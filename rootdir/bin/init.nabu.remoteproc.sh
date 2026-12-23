#!/vendor/bin/sh
# ACK 7.3: start a remoteproc by its /sys/class/remoteproc/*/name.
# Usage: init.nabu.remoteproc.sh <name>
# The MPSS (modem) node has auto_boot=false in the upstream SM8150 DTS and
# must be started explicitly once its firmware is available.
set -u

name="${1:-}"
[ -n "$name" ] || exit 2

for r in /sys/class/remoteproc/remoteproc*; do
    [ -d "$r" ] || continue
    rn="$(cat "$r/name" 2>/dev/null)"
    [ "$rn" = "$name" ] || continue
    st="$(cat "$r/state" 2>/dev/null)"
    [ "$st" = "offline" ] || exit 0
    echo start > "$r/state"
    exit $?
done

exit 1
