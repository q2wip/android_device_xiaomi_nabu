#!/usr/bin/env bash
# Check the actual Nabu vendor image, including vendor-only rebuilds.
# Usage: tools/check-dt2w.sh vendor.img [expected-kernel-release]
set -euo pipefail
export LC_ALL=C

image=${1:?usage: check-dt2w.sh vendor.img [expected-kernel-release]}
expected=${2:-}
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
fail() { echo "DT2W: $*" >&2; exit 1; }

# The Android host copy of dump.erofs can lack --cat.
if dump.erofs --help 2>&1 | grep -F -- '--cat' >/dev/null; then
    mkdir -p "$tmp"/{lib/modules,etc}
    for f in lib/modules/{drm_notifier,msm,panel-novatek-nt36523,nt36523_ts}.ko \
             lib/modules/{modules.dep,modules.load} etc/init.insmod.touch.cfg; do
        dump.erofs --cat --path="/$f" "$image" > "$tmp/$f"
    done
else
    base=$(cd "$(dirname "$0")/../../../.." && pwd)
    fsck="$base/out/host/linux-x86/bin/fsck.erofs"
    [[ -x "$fsck" ]] || fsck=fsck.erofs
    "$fsck" --no-preserve --extract="$tmp" "$image"
fi

cd "$tmp/lib/modules"
panel=panel-novatek-nt36523
# The S113 test image and the later regressed images had identical vermagic.
# Require the panel driver's stale-event check added with the ordering fix.
grep -aFq 'DT2W missed DSI video stop' "$panel.ko" ||
    fail "panel lacks the post-unprepare sleep fix"
# The original msm.ko only notified unblank and early blank. The bonded
# path also has to notify VIDEO_STOPPED (possibly cloned by ThinLTO).
calls=$(readelf -Wr msm.ko | awk '
    /R_AARCH64_(CALL26|JUMP26)/ && / mi_drm_notifier_call_chain / { n++ }
    END { print n+0 }')
(( calls >= 3 )) || fail "msm.ko lacks a third DRM notification call site"
for mod in drm_notifier msm "$panel" nt36523_ts; do
    release=$(grep -aoE 'vermagic=[^[:space:][:cntrl:]]+' "$mod.ko") ||
        fail "missing vermagic in $mod.ko"
    release=${release#vermagic=}
    [[ -n "$expected" ]] || expected=$release
    [[ "$release" == "$expected" ]] || fail "$mod.ko is $release, expected $expected"
    if [[ "$mod" != nt36523_ts ]]; then
        grep -Fxq "$mod" modules.load || fail "missing $mod in modules.load"
    fi
done
for mod in msm "$panel" nt36523_ts; do
    grep -Eq "^/vendor/lib/modules/$mod\\.ko:.* /vendor/lib/modules/drm_notifier\\.ko( |$)" modules.dep ||
        fail "$mod lacks drm_notifier dependency"
done
grep -Fxq 'modprobe|nt36523_ts' "$tmp/etc/init.insmod.touch.cfg" ||
    fail "missing late touch load"
echo "DT2W image check OK ($expected)"
