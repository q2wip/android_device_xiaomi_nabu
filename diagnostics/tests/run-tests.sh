#!/bin/sh
# Offline simulation for init.insmod.sh / init.insmod.watch.sh.
# Uses mock modprobe/insmod/setprop/getprop in PATH; no Android build, no device.
#
# Usage: sh diagnostics/tests/run-tests.sh

SCRIPT_DIR=$(CDPATH= cd -- "$(dirname -- "$0")" && pwd)
ROOT=$(CDPATH= cd -- "$SCRIPT_DIR/../.." && pwd)
LOADER="$ROOT/modules/init.insmod.sh"
WATCH="$ROOT/modules/init.insmod.watch.sh"
QCOM_CFG="$ROOT/modules/init.insmod.qcom.cfg"
TOUCH_CFG="$ROOT/modules/init.insmod.touch.cfg"

PASS=0
FAIL=0
TMP_ROOT=$(mktemp -d "${TMPDIR:-/tmp}/nabu-insmod-test.XXXXXX")
trap 'rm -rf "$TMP_ROOT"' EXIT INT TERM

MOCKBIN="$TMP_ROOT/mockbin"
mkdir -p "$MOCKBIN"

cat > "$MOCKBIN/setprop" <<'EOF'
#!/bin/sh
[ "$#" -ge 2 ] || exit 1
printf 'setprop %s=%s\n' "$1" "$2" >> "$MOCK_CALL_LOG"
printf '%s' "$2" > "$MOCK_STATE_DIR/$1"
exit 0
EOF

cat > "$MOCKBIN/getprop" <<'EOF'
#!/bin/sh
[ "$#" -eq 1 ] || { printf 'usage: getprop name\n' >&2; exit 1; }
printf 'getprop %s\n' "$1" >> "$MOCK_CALL_LOG"
if [ -f "$MOCK_STATE_DIR/$1" ]; then
    cat "$MOCK_STATE_DIR/$1"
    printf '\n'
fi
exit 0
EOF

cat > "$MOCKBIN/modprobe" <<'EOF'
#!/bin/sh
printf 'modprobe %s\n' "$*" >> "$MOCK_CALL_LOG"
case "${MOCK_MODPROBE_MODE:-ok}" in
    ok)
        exit 0
        ;;
    fail)
        printf 'mock modprobe: forced failure\n' >&2
        exit 1
        ;;
    sleep)
        exec sleep "${MOCK_MODPROBE_SLEEP:-30}"
        ;;
    *)
        printf 'mock modprobe: unknown mode\n' >&2
        exit 2
        ;;
esac
EOF

cat > "$MOCKBIN/insmod" <<'EOF'
#!/bin/sh
printf 'insmod %s\n' "$*" >> "$MOCK_CALL_LOG"
case "${MOCK_INSMOD_MODE:-ok}" in
    ok)
        exit 0
        ;;
    fail)
        printf 'mock insmod: forced failure\n' >&2
        exit 1
        ;;
    *)
        exit 2
        ;;
esac
EOF

chmod 0755 "$MOCKBIN/setprop" "$MOCKBIN/getprop" "$MOCKBIN/modprobe" "$MOCKBIN/insmod"
export PATH="$MOCKBIN:$PATH"

new_case() {
    CASE_DIR=$(mktemp -d "$TMP_ROOT/case.XXXXXX")
    export MOCK_STATE_DIR="$CASE_DIR/state"
    export MOCK_CALL_LOG="$CASE_DIR/calls.log"
    export INIT_INSMOD_MODDIR="$CASE_DIR/modules"
    mkdir -p "$MOCK_STATE_DIR" "$INIT_INSMOD_MODDIR"
    : > "$MOCK_CALL_LOG"
    printf 'mock_mod_a\nmock_mod_b\n' > "$INIT_INSMOD_MODDIR/modules.load"
    unset INIT_INSMOD_MODPROBE_TIMEOUT MOCK_MODPROBE_MODE MOCK_MODPROBE_SLEEP MOCK_INSMOD_MODE
    OUT="$CASE_DIR/out.log"
}

prop() {
    if [ -f "$MOCK_STATE_DIR/$1" ]; then
        cat "$MOCK_STATE_DIR/$1"
    fi
}

assert_eq() {
    _name="$1"
    _expected="$2"
    _actual="$3"
    if [ "$_expected" = "$_actual" ]; then
        PASS=$((PASS + 1))
        printf 'PASS: %s (%s)\n' "$_name" "$_actual"
    else
        FAIL=$((FAIL + 1))
        printf 'FAIL: %s: expected=%s actual=%s\n' "$_name" "$_expected" "$_actual"
    fi
}

assert_contains() {
    _name="$1"
    _needle="$2"
    _file="$3"
    if grep -Fq -- "$_needle" "$_file"; then
        PASS=$((PASS + 1))
        printf 'PASS: %s\n' "$_name"
    else
        FAIL=$((FAIL + 1))
        printf 'FAIL: %s: missing [%s] in %s\n' "$_name" "$_needle" "$_file"
        sed 's/^/  | /' "$_file" | head -60
    fi
}

assert_not_contains() {
    _name="$1"
    _needle="$2"
    _file="$3"
    if grep -Fq -- "$_needle" "$_file"; then
        FAIL=$((FAIL + 1))
        printf 'FAIL: %s: unexpected [%s] in %s\n' "$_name" "$_needle" "$_file"
    else
        PASS=$((PASS + 1))
        printf 'PASS: %s\n' "$_name"
    fi
}

run_loader() {
    _cfg="$1"
    sh "$LOADER" "$_cfg" > "$OUT" 2>&1
    RC=$?
}

# --- Syntax checks ---------------------------------------------------------
for _bin in sh dash; do
    if command -v "$_bin" >/dev/null 2>&1; then
        if "$_bin" -n "$LOADER" && "$_bin" -n "$WATCH"; then
            PASS=$((PASS + 1))
            printf 'PASS: %s syntax check\n' "$_bin"
        else
            FAIL=$((FAIL + 1))
            printf 'FAIL: %s syntax check\n' "$_bin"
        fi
    fi
done
if command -v busybox >/dev/null 2>&1; then
    if busybox sh -n "$LOADER" && busybox sh -n "$WATCH"; then
        PASS=$((PASS + 1))
        printf 'PASS: busybox sh syntax check\n'
    else
        FAIL=$((FAIL + 1))
        printf 'FAIL: busybox sh syntax check\n'
    fi
fi

# --- 1. Success branch -----------------------------------------------------
new_case
export MOCK_MODPROBE_MODE=ok
run_loader "$QCOM_CFG"
assert_eq "success rc" "0" "$RC"
assert_eq "success status" "ok" "$(prop vendor.all.modules.status)"
assert_eq "success ready" "1" "$(prop vendor.all.modules.ready)"
assert_eq "success done" "1" "$(prop vendor.all.modules.done)"
assert_eq "success errors" "0" "$(prop vendor.all.modules.errors)"
assert_contains "success logs action" "action=modprobe" "$OUT"
assert_contains "success logs ok rc" "result=ok rc=0" "$OUT"
assert_contains "success summary" "status=ok ready=1 done=1" "$OUT"
assert_contains "success invokes modprobe -v -a -d" "modprobe -v -a -d $INIT_INSMOD_MODDIR" "$MOCK_CALL_LOG"
assert_contains "success passes modules.load entries" "mock_mod_a mock_mod_b" "$MOCK_CALL_LOG"

# --- 2. Failure branch -----------------------------------------------------
new_case
export MOCK_MODPROBE_MODE=fail
run_loader "$QCOM_CFG"
assert_eq "failure rc" "1" "$RC"
assert_eq "failure status" "failed" "$(prop vendor.all.modules.status)"
assert_eq "failure ready" "0" "$(prop vendor.all.modules.ready)"
assert_eq "failure done" "1" "$(prop vendor.all.modules.done)"
assert_eq "failure errors" "1" "$(prop vendor.all.modules.errors)"
assert_contains "failure logs error rc" "ERROR" "$OUT"
assert_contains "failure logs result" "result=failed rc=1" "$OUT"
assert_contains "failure summary" "status=failed ready=0 done=1" "$OUT"
assert_not_contains "failure never sets ready=1" "vendor.all.modules.ready=1" "$MOCK_CALL_LOG"

# --- 3. Timeout branch (per-modprobe bound) --------------------------------
new_case
T0=$(date +%s)
export INIT_INSMOD_MODPROBE_TIMEOUT=1 MOCK_MODPROBE_MODE=sleep MOCK_MODPROBE_SLEEP=10
run_loader "$QCOM_CFG"
T1=$(date +%s)
ELAPSED=$((T1 - T0))
assert_eq "timeout rc" "124" "$RC"
assert_eq "timeout status" "timeout" "$(prop vendor.all.modules.status)"
assert_eq "timeout ready" "0" "$(prop vendor.all.modules.ready)"
assert_eq "timeout done" "1" "$(prop vendor.all.modules.done)"
assert_eq "timeout errors" "1" "$(prop vendor.all.modules.errors)"
assert_contains "timeout logs result" "result=timeout" "$OUT"
assert_contains "timeout summary" "status=timeout ready=0 done=1" "$OUT"
assert_not_contains "timeout never sets ready=1" "vendor.all.modules.ready=1" "$MOCK_CALL_LOG"
if [ "$ELAPSED" -le 5 ]; then
    PASS=$((PASS + 1))
    printf 'PASS: timeout bounded elapsed=%ss (<=5s)\n' "$ELAPSED"
else
    FAIL=$((FAIL + 1))
    printf 'FAIL: timeout elapsed=%ss (>5s)\n' "$ELAPSED"
fi

# --- 4. Watchdog timeout branch -------------------------------------------
new_case
printf 'running' > "$MOCK_STATE_DIR/vendor.all.modules.status"
printf '0' > "$MOCK_STATE_DIR/vendor.all.modules.ready"
printf '0' > "$MOCK_STATE_DIR/vendor.all.modules.done"
T0=$(date +%s)
sh "$WATCH" vendor.all.modules 1 > "$OUT" 2>&1
RC=$?
T1=$(date +%s)
ELAPSED=$((T1 - T0))
assert_eq "watchdog timeout rc" "124" "$RC"
assert_eq "watchdog timeout status" "timeout" "$(prop vendor.all.modules.status)"
assert_eq "watchdog timeout ready" "0" "$(prop vendor.all.modules.ready)"
assert_eq "watchdog timeout done" "1" "$(prop vendor.all.modules.done)"
assert_contains "watchdog logs timeout" "timeout after 1s" "$OUT"
assert_not_contains "watchdog never sets ready=1" "vendor.all.modules.ready=1" "$MOCK_CALL_LOG"
if [ "$ELAPSED" -le 4 ]; then
    PASS=$((PASS + 1))
    printf 'PASS: watchdog bounded elapsed=%ss (<=4s)\n' "$ELAPSED"
else
    FAIL=$((FAIL + 1))
    printf 'FAIL: watchdog elapsed=%ss (>4s)\n' "$ELAPSED"
fi

# --- 5. Watchdog exits immediately when loader already done ----------------
new_case
printf 'ok' > "$MOCK_STATE_DIR/vendor.all.modules.status"
printf '1' > "$MOCK_STATE_DIR/vendor.all.modules.ready"
printf '1' > "$MOCK_STATE_DIR/vendor.all.modules.done"
T0=$(date +%s)
sh "$WATCH" vendor.all.modules 5 > "$OUT" 2>&1
RC=$?
T1=$(date +%s)
ELAPSED=$((T1 - T0))
assert_eq "watchdog early-done rc" "0" "$RC"
assert_eq "watchdog early-done status unchanged" "ok" "$(prop vendor.all.modules.status)"
assert_eq "watchdog early-done ready unchanged" "1" "$(prop vendor.all.modules.ready)"
assert_contains "watchdog logs completion" "completed before timeout" "$OUT"
if [ "$ELAPSED" -le 2 ]; then
    PASS=$((PASS + 1))
    printf 'PASS: watchdog early-done elapsed=%ss (<=2s)\n' "$ELAPSED"
else
    FAIL=$((FAIL + 1))
    printf 'FAIL: watchdog early-done elapsed=%ss (>2s)\n' "$ELAPSED"
fi

# --- 6. Late loader completion after watchdog timeout keeps timeout/ready=0 --
new_case
export MOCK_MODPROBE_MODE=sleep MOCK_MODPROBE_SLEEP=2 INIT_INSMOD_MODPROBE_TIMEOUT=10
( sh "$LOADER" "$QCOM_CFG" > "$OUT" 2>&1; printf '%s' "$?" > "$CASE_DIR/loader.rc" ) &
LOADER_PID=$!
_i=0
while [ "$_i" -lt 50 ]; do
    if [ "$(prop vendor.all.modules.done)" = "0" ] && [ "$(prop vendor.all.modules.status)" = "running" ]; then
        break
    fi
    sleep 0.1 2>/dev/null || sleep 1
    _i=$((_i + 1))
done
sh "$WATCH" vendor.all.modules 1 > "$CASE_DIR/watch.log" 2>&1
WATCH_RC=$?
wait "$LOADER_PID"
LATE_RC=$(cat "$CASE_DIR/loader.rc" 2>/dev/null)
assert_eq "late watchdog rc" "124" "$WATCH_RC"
assert_eq "late loader rc" "124" "$LATE_RC"
assert_eq "late keeps timeout status" "timeout" "$(prop vendor.all.modules.status)"
assert_eq "late keeps ready=0" "0" "$(prop vendor.all.modules.ready)"
assert_eq "late keeps done=1" "1" "$(prop vendor.all.modules.done)"
assert_contains "late logs timeout preserved" "late completion after watchdog timeout" "$OUT"
assert_not_contains "late never sets ready=1" "vendor.all.modules.ready=1" "$MOCK_CALL_LOG"

# --- 7. Touch loader uses separate state namespace -------------------------
new_case
printf 'ok' > "$MOCK_STATE_DIR/vendor.all.modules.status"
printf '1' > "$MOCK_STATE_DIR/vendor.all.modules.ready"
printf '1' > "$MOCK_STATE_DIR/vendor.all.modules.done"
printf '0' > "$MOCK_STATE_DIR/vendor.all.modules.errors"
export MOCK_MODPROBE_MODE=fail
run_loader "$TOUCH_CFG"
assert_eq "touch failure rc" "1" "$RC"
assert_eq "touch failure status" "failed" "$(prop vendor.nabu.touch.modules.status)"
assert_eq "touch failure ready" "0" "$(prop vendor.nabu.touch.modules.ready)"
assert_eq "touch failure done" "1" "$(prop vendor.nabu.touch.modules.done)"
assert_eq "touch failure errors" "1" "$(prop vendor.nabu.touch.modules.errors)"
assert_eq "touch failure leaves qcom ready" "1" "$(prop vendor.all.modules.ready)"
assert_eq "touch failure leaves qcom status" "ok" "$(prop vendor.all.modules.status)"
assert_eq "touch failure leaves qcom done" "1" "$(prop vendor.all.modules.done)"
assert_contains "touch invokes nt36523_ts" "modprobe -v -a -d $INIT_INSMOD_MODDIR nt36523_ts" "$MOCK_CALL_LOG"

# --- 8. Missing modules.load is a real failure ------------------------------
new_case
rm -f "$INIT_INSMOD_MODDIR/modules.load"
run_loader "$QCOM_CFG"
assert_eq "missing modules.load rc" "1" "$RC"
assert_eq "missing modules.load status" "failed" "$(prop vendor.all.modules.status)"
assert_eq "missing modules.load ready" "0" "$(prop vendor.all.modules.ready)"
assert_eq "missing modules.load done" "1" "$(prop vendor.all.modules.done)"
assert_contains "missing modules.load logs reason" "modules.load-unreadable" "$OUT"

# --- 9. insmod failure is a real failure ------------------------------------
new_case
cat > "$CASE_DIR/insmod.cfg" <<'EOF'
state|vendor.test.insmod
insmod|/vendor/lib/modules/mock.ko
EOF
export MOCK_INSMOD_MODE=fail
run_loader "$CASE_DIR/insmod.cfg"
assert_eq "insmod failure rc" "1" "$RC"
assert_eq "insmod failure status" "failed" "$(prop vendor.test.insmod.status)"
assert_eq "insmod failure ready" "0" "$(prop vendor.test.insmod.ready)"
assert_eq "insmod failure done" "1" "$(prop vendor.test.insmod.done)"
assert_eq "insmod failure errors" "1" "$(prop vendor.test.insmod.errors)"
assert_contains "insmod failure logs error" "action=insmod arg=/vendor/lib/modules/mock.ko result=failed rc=1" "$OUT"

printf '\nSUMMARY: pass=%d fail=%d\n' "$PASS" "$FAIL"
[ "$FAIL" -eq 0 ]
