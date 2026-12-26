#!/usr/bin/env bash
# S110 B8 休眠/唤醒前后快照纯本地解析器（不访问设备、不触发 suspend）。
# 输入目录需包含 preflight-readonly.sh 或 observe-window.sh 生成的：
#   suspend_stats.txt, system.txt, services.txt, devices.txt, dmesg.log
# 用法: analyze-suspend-delta.sh <before_dir> <after_dir>
# 退出码: 0=PASS, 1=FAIL, 2=参数/文件/字段缺失
set -u

usage() {
  cat <<'EOF'
用法: analyze-suspend-delta.sh <before_dir> <after_dir>
判定（全部满足才 PASS）:
  - suspend_stats success 增量 > 0，fail 与 failed_* 增量 = 0
  - boot_id 前后一致（休眠窗口内未发生整机启动）
  - after 中 vendor.hexagonrpcd-sdsp=running、vendor.sensors-hal-nabu=running，
    fastrpc_sdsp=present
  - dmesg 新增 Transfer while suspended = 0
  - dmesg 新增 wakealarm fd failed（HealthLoop）= 0
  - dmesg 新增 rpmsg_dev_probe / Assign memory protection call failed -22 = 0
退出码: 0 PASS, 1 FAIL, 2 输入错误/文件缺失
EOF
}

if [ "$#" -ne 2 ]; then usage >&2; exit 2; fi
case "$1" in -h|--help) usage; exit 0 ;; esac
BEFORE="$1"
AFTER="$2"

for d in "$BEFORE" "$AFTER"; do
  if [ ! -d "$d" ]; then printf 'ERROR: 目录不存在: %s\n' "$d" >&2; exit 2; fi
done

REQ_FILES=(suspend_stats.txt system.txt services.txt devices.txt dmesg.log)
MISSING=()
for d in "$BEFORE" "$AFTER"; do
  for f in "${REQ_FILES[@]}"; do
    [ -f "$d/$f" ] || MISSING+=("$d/$f")
  done
done
if [ "${#MISSING[@]}" -gt 0 ]; then
  printf 'ERROR: 缺少必需快照文件:\n' >&2
  for m in "${MISSING[@]}"; do printf '  - %s\n' "$m" >&2; done
  exit 2
fi

kv() {
  local file="$1" key="$2" v
  v="$(grep -m1 "^${key}=" "$file" 2>/dev/null | cut -d= -f2- | tr -d '\r')" || true
  printf '%s' "$v"
}

is_int() {
  case "$1" in ''|*[!0-9-]*) return 1 ;; *) return 0 ;; esac
}

count_re() {
  local file="$1" pat="$2" n
  n="$(grep -cE "$pat" "$file" 2>/dev/null)" || true
  printf '%s' "${n:-0}"
}

svc_state() {
  local file="$1" svc="$2" v
  v="$(grep -m1 "^${svc}=" "$file" 2>/dev/null | sed -n "s/^${svc}=\\([^ ]*\\).*/\\1/p" | tr -d '\r')" || true
  printf '%s' "${v:-NA}"
}

FAILS=0
PASS_LINES=0

print_check() {
  local name="$1" ok="$2" detail="$3"
  local tag="PASS"
  if [ "$ok" != "yes" ]; then tag="FAIL"; FAILS=$((FAILS + 1)); else PASS_LINES=$((PASS_LINES + 1)); fi
  printf '%-42s | %-4s | %s\n' "$name" "$tag" "$detail"
}

S_B="$(kv "$BEFORE/suspend_stats.txt" success)"
S_A="$(kv "$AFTER/suspend_stats.txt" success)"
F_B="$(kv "$BEFORE/suspend_stats.txt" fail)"
F_A="$(kv "$AFTER/suspend_stats.txt" fail)"
if ! is_int "$S_B" || ! is_int "$S_A" || ! is_int "$F_B" || ! is_int "$F_A"; then
  printf 'ERROR: suspend_stats.txt 缺少可解析的 success/fail（before success=%s fail=%s; after success=%s fail=%s）\n' "$S_B" "$F_B" "$S_A" "$F_A" >&2
  exit 2
fi

BOOT_B="$(kv "$BEFORE/system.txt" boot_id)"
BOOT_A="$(kv "$AFTER/system.txt" boot_id)"
if [ -z "$BOOT_B" ] || [ -z "$BOOT_A" ] || [ "$BOOT_B" = "NA" ] || [ "$BOOT_A" = "NA" ]; then
  printf 'ERROR: system.txt 缺少 boot_id（before=%s after=%s）\n' "$BOOT_B" "$BOOT_A" >&2
  exit 2
fi

printf '=== S110 B8 suspend delta analysis ===\n'
printf 'before=%s\n' "$BEFORE"
printf 'after=%s\n' "$AFTER"
printf 'boot_id before=%s after=%s\n' "$BOOT_B" "$BOOT_A"
printf '\n%-42s | %-4s | %s\n' "检查项" "结果" "before -> after / delta / 状态"
printf '%s\n' "------------------------------------------------"

S_DELTA=$((S_A - S_B))
F_DELTA=$((F_A - F_B))
printf '%-42s | %-4s | %s\n' "suspend success" "INFO" "$S_B -> $S_A (delta=$S_DELTA)"
print_check "success 增量 > 0" "$([ "$S_DELTA" -gt 0 ] && echo yes || echo no)" "$S_B -> $S_A (delta=$S_DELTA)"
print_check "fail 增量 = 0" "$([ "$F_DELTA" -eq 0 ] && echo yes || echo no)" "$F_B -> $F_A (delta=$F_DELTA)"

FAILED_BAD=0
for key in failed_freeze failed_prepare failed_resume failed_resume_early failed_resume_noirq failed_suspend failed_suspend_late failed_suspend_noirq; do
  vb="$(kv "$BEFORE/suspend_stats.txt" "$key")"; va="$(kv "$AFTER/suspend_stats.txt" "$key")"
  vb="${vb:-0}"; va="${va:-0}"
  if ! is_int "$vb" || ! is_int "$va"; then
    printf '%-42s | FAIL | %s before=%s after=%s（非整数）\n' "$key 增量 = 0" "$key" "$vb" "$va"
    FAILED_BAD=$((FAILED_BAD + 1))
    continue
  fi
  dv=$((va - vb))
  if [ "$dv" -ne 0 ]; then
    printf '%-42s | FAIL | %s -> %s (delta=%s)\n' "$key 增量 = 0" "$vb" "$va" "$dv"
    FAILED_BAD=$((FAILED_BAD + 1))
  fi
done
print_check "failed_* 各子项增量 = 0" "$([ "$FAILED_BAD" -eq 0 ] && echo yes || echo no)" "未通过子项数=$FAILED_BAD"

print_check "boot_id 前后一致" "$([ "$BOOT_B" = "$BOOT_A" ] && echo yes || echo no)" "$BOOT_B -> $BOOT_A"

HEX_B="$(svc_state "$BEFORE/services.txt" vendor.hexagonrpcd-sdsp)"
HEX_A="$(svc_state "$AFTER/services.txt" vendor.hexagonrpcd-sdsp)"
HAL_B="$(svc_state "$BEFORE/services.txt" vendor.sensors-hal-nabu)"
HAL_A="$(svc_state "$AFTER/services.txt" vendor.sensors-hal-nabu)"
FRPC_B="$(kv "$BEFORE/devices.txt" fastrpc_sdsp)"
FRPC_A="$(kv "$AFTER/devices.txt" fastrpc_sdsp)"

print_check "hexagonrpcd 状态 after=running" "$([ "$HEX_A" = "running" ] && echo yes || echo no)" "$HEX_B -> $HEX_A"
print_check "sensors-hal-nabu 状态 after=running" "$([ "$HAL_A" = "running" ] && echo yes || echo no)" "$HAL_B -> $HAL_A"
print_check "fastrpc_sdsp 节点 after=present" "$([ "$FRPC_A" = "present" ] && echo yes || echo no)" "$FRPC_B -> $FRPC_A"

TR_B="$(count_re "$BEFORE/dmesg.log" 'Transfer while suspended')"
TR_A="$(count_re "$AFTER/dmesg.log" 'Transfer while suspended')"
TR_D=$((TR_A - TR_B))
print_check "Transfer while suspended 新增 = 0" "$([ "$TR_D" -eq 0 ] && echo yes || echo no)" "$TR_B -> $TR_A (delta=$TR_D)"

WK_B="$(count_re "$BEFORE/dmesg.log" 'wakealarm.*fd.*fail|wakealarm fd failed')"
WK_A="$(count_re "$AFTER/dmesg.log" 'wakealarm.*fd.*fail|wakealarm fd failed')"
WK_D=$((WK_A - WK_B))
print_check "wakealarm fd failed 新增 = 0" "$([ "$WK_D" -eq 0 ] && echo yes || echo no)" "$WK_B -> $WK_A (delta=$WK_D)"

M22_B="$(count_re "$BEFORE/dmesg.log" 'rpmsg_dev_probe.*-22|Assign memory protection call failed -22')"
M22_A="$(count_re "$AFTER/dmesg.log" 'rpmsg_dev_probe.*-22|Assign memory protection call failed -22')"
M22_D=$((M22_A - M22_B))
print_check "rpmsg/SCM -22 新增 = 0" "$([ "$M22_D" -eq 0 ] && echo yes || echo no)" "$M22_B -> $M22_A (delta=$M22_D)"

printf '\n'
if [ "$FAILS" -eq 0 ]; then
  printf 'RESULT: PASS（全部 %s 项通过）\n' "$PASS_LINES"
  exit 0
fi
printf 'RESULT: FAIL（%s 项未通过，%s 项通过）\n' "$FAILS" "$PASS_LINES"
exit 1
