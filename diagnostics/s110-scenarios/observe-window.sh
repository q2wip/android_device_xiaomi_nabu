#!/usr/bin/env bash
# S110 被动只读观测窗口。
# 用法: observe-window.sh <场景标签> <秒数> [--out-dir DIR] [--serial ID] [--interval SEC] [--dry-run]
# 说明:
#   - 在用户手动物理操作（旋转平板、灭屏双击、插 USB-C 小尾巴/模拟耳机、连接蓝牙耳机、
#     开合键盘盖、手动休眠/唤醒等）期间，只定时采集只读快照。
#   - 绝不代替用户发送按键/触控/设置/开关/音频/相机/RTC/sysfs 写操作。
#   - before/ 与 after/ 子目录兼容 analyze-suspend-delta.sh（B8 前后对比）。
#   - --dry-run 只打印将执行的 adb 只读命令，不访问设备。
set -u

SERIAL="${ADB_SERIAL:-2d3c290a}"
OUT_DIR=""
INTERVAL=3
DRY_RUN=0
LABEL=""
DURATION=""

usage() {
  cat <<'EOF'
用法: observe-window.sh <场景标签> <秒数> [选项]
  --out-dir <dir>    输出目录（默认 /home/qtx/s110-work/scenario-results/observe-<标签>-<UTC时间>）
  --serial <id>      ADB 设备序列号（默认 2d3c290a 或 $ADB_SERIAL）
  --interval <sec>   采样间隔秒数（默认 3）
  --dry-run          仅打印将运行的 adb 只读命令，不执行
示例:
  observe-window.sh A14-dt2w 30
  observe-window.sh B8-suspend 60 --out-dir /home/qtx/s110-work/scenario-results/b8-manual
EOF
}

if [ "$#" -lt 2 ]; then usage >&2; exit 2; fi
LABEL="$1"; DURATION="$2"; shift 2
case "$DURATION" in ''|*[!0-9]*) printf '秒数必须为正整数: %s\n' "$DURATION" >&2; exit 2 ;; esac
if [ "$DURATION" -lt 1 ] || [ "$DURATION" -gt 86400 ]; then printf '秒数超出允许范围(1..86400): %s\n' "$DURATION" >&2; exit 2; fi
while [ "$#" -gt 0 ]; do
  case "$1" in
    --out-dir) OUT_DIR="${2:?missing out-dir}"; shift 2 ;;
    --serial) SERIAL="${2:?missing serial}"; shift 2 ;;
    --interval) INTERVAL="${2:?missing interval}"; shift 2 ;;
    --dry-run) DRY_RUN=1; shift ;;
    -h|--help) usage; exit 0 ;;
    *) printf '未知参数: %s\n' "$1" >&2; usage >&2; exit 2 ;;
  esac
done
case "$INTERVAL" in ''|*[!0-9]*) printf '间隔必须为正整数: %s\n' "$INTERVAL" >&2; exit 2 ;; esac
if [ "$INTERVAL" -lt 1 ]; then printf '间隔必须 >=1: %s\n' "$INTERVAL" >&2; exit 2; fi

SAFE_LABEL="$(printf '%s' "$LABEL" | tr -c 'A-Za-z0-9._-' '_')"
if [ -z "$OUT_DIR" ]; then
  OUT_DIR="/home/qtx/s110-work/scenario-results/observe-${SAFE_LABEL}-$(date -u +%Y%m%d-%H%M%SZ)"
fi

print_dry_run() {
  printf '# observe-window.sh --dry-run（仅打印只读 adb 命令，不执行）\n'
  printf 'label=%s duration=%ss interval=%ss serial=%s\n' "$LABEL" "$DURATION" "$INTERVAL" "$SERIAL"
  printf 'out_dir=%s\n' "$OUT_DIR"
  printf 'adb -s %s get-state\n' "$SERIAL"
  printf "adb -s %s shell sh -s   # before/ 只读快照: cat /proc,getprop,dumpsys,ls,su -c ls；写入本地 before/{system,suspend_stats,services,devices}.txt 与 dmesg.log\n" "$SERIAL"
  printf "adb -s %s shell date '+%%m-%%d %%H:%%M:%%S.000'   # 仅取设备时间作为 logcat -T 起点\n" "$SERIAL"
  printf "adb -s %s shell sh -s   # 每 %ss 一次只读采样到本地 samples/sample-NNN.txt（settings get,dumpsys,cat sysfs,ls /dev）\n" "$SERIAL" "$INTERVAL"
  printf "adb -s %s shell logcat -d -T '<start_ts>'   # 周期性增量日志与结束时权威增量到本地 logcat-*.log（不清缓冲）\n" "$SERIAL"
  printf "adb -s %s shell dmesg   # 每轮只读 dmesg 到本地 dmesg-samples/ 与 after/dmesg.log\n" "$SERIAL"
  printf "adb -s %s shell sh -s   # after/ 只读快照（同 before/）\n" "$SERIAL"
  printf "adb -s %s shell sh -s   # 结束时权威 logcat -d -T <start_ts> 到本地 logcat-delta.log\n" "$SERIAL"
  printf '本地: 计算 diff 摘要、写 summary.txt（不发送任何设备写命令）\n'
}

if [ "$DRY_RUN" -eq 1 ]; then
  print_dry_run
  exit 0
fi

if ! command -v adb >/dev/null 2>&1; then
  printf 'ERROR: 本机未找到 adb。\n' >&2
  exit 2
fi
STATE_OUT="$(timeout 15 adb -s "$SERIAL" get-state 2>&1)" || true
if [ "$(printf '%s' "$STATE_OUT" | tr -d '\r\n')" != "device" ]; then
  printf 'ERROR: 设备 %s 不在线: %s\n' "$SERIAL" "$STATE_OUT" >&2
  exit 2
fi

mkdir -p "$OUT_DIR/before" "$OUT_DIR/after" "$OUT_DIR/samples" "$OUT_DIR/dmesg-samples" "$OUT_DIR/commands" || exit 2
OUT_DIR="$(cd "$OUT_DIR" && pwd)"
CMDS_LOG="$OUT_DIR/commands.log"
ERRORS_LOG="$OUT_DIR/errors.log"
: > "$CMDS_LOG"
: > "$ERRORS_LOG"

log_cmd() {
  local ts rc desc cmd
  ts="$(date -u +%Y-%m-%dT%H:%M:%SZ)"
  rc="$1"; desc="$2"; cmd="$3"
  printf '%s\trc=%s\t%s\t%s\n' "$ts" "$rc" "$desc" "$cmd" >> "$CMDS_LOG"
}

err_note() {
  printf '%s\t%s\n' "$(date -u +%Y-%m-%dT%H:%M:%SZ)" "$1" >> "$ERRORS_LOG"
}

capture_to_file() {
  local out="$1"
  local tmo="$2"
  local desc="$3"
  local script="$OUT_DIR/commands/$(basename "$out").sh"
  cat > "$script"
  local ts rc=0 cmd
  ts="$(date -u +%Y-%m-%dT%H:%M:%SZ)"
  cmd="timeout $tmo adb -s $SERIAL shell sh -s < $script"
  {
    printf '# file=%s\n# collected_utc=%s\n# command=%s\n' "$out" "$ts" "$cmd"
  } > "$out"
  local tmp="$out.raw"
  timeout "$tmo" adb -s "$SERIAL" shell sh -s < "$script" > "$tmp" 2>&1
  rc=$?
  cat "$tmp" >> "$out"
  rm -f "$tmp"
  printf '# rc=%s\n' "$rc" >> "$out"
  log_cmd "$rc" "$desc" "$cmd"
  if [ "$rc" -ne 0 ]; then err_note "command failed rc=$rc: $desc ($cmd)"; return 1; fi
  return 0
}

# ---------- 单次只读样本快照（samples / observe-state） ----------
capture_sample() {
  local out="$1"
  cat > "$OUT_DIR/commands/sample.sh" <<'REMOTE'
kv() {
  v=$(printf '%s' "$2" | tr '\r\n\t' '   ' | sed 's/  */ /g; s/^ //; s/ $//')
  printf '%s=%s\n' "$1" "$v"
}
kv ts_utc "$(date -u +%Y-%m-%dT%H:%M:%SZ)"
kv ts_cst "$(date '+%Y-%m-%d %H:%M:%S %Z')"
kv uptime "$(cat /proc/uptime 2>/dev/null || echo NA)"
kv boot_id "$(cat /proc/sys/kernel/random/boot_id 2>/dev/null || echo NA)"
kv wakefulness "$(dumpsys power 2>/dev/null | grep 'mWakefulness=' | sed -n '1p')"
kv display_state "$(dumpsys display 2>/dev/null | grep -E '^ +mState=' | sed -n '1p')"
kv sf_active_mode "$(dumpsys SurfaceFlinger 2>/dev/null | grep 'activeMode=' | sed -n '1p')"
kv accelerometer_rotation "$(settings get system accelerometer_rotation 2>/dev/null || echo NA)"
kv user_rotation "$(settings get system user_rotation 2>/dev/null || echo NA)"
kv sensors_total "$(dumpsys sensorservice 2>/dev/null | grep -E 'Total [0-9]+ h/w sensors' | sed -n '1p')"
kv sensor_ts_last "$(dumpsys sensorservice 2>/dev/null | awk '/^lsm6dso: last/{f=1} f&&/ts=/{last=$0} f&&/^Active sensors:/{f=0} END{if(last!=""){match(last,/ts=[0-9.]+/); if(RLENGTH>0) print substr(last,RSTART+3,RLENGTH-3)}}')"
kv hex_state "$(getprop init.svc.vendor.hexagonrpcd-sdsp 2>/dev/null | tr -d '\r')"
kv hex_pid "$(getprop init.svc_debug_pid.vendor.hexagonrpcd-sdsp 2>/dev/null | tr -d '\r')"
kv sensors_hal_state "$(getprop init.svc.vendor.sensors-hal-nabu 2>/dev/null | tr -d '\r')"
kv fastrpc_sdsp "$([ -e /dev/fastrpc-sdsp ] && echo present || echo absent)"
usb_ids=""
for d in /sys/bus/usb/devices/*; do [ -f "$d/idVendor" ] || continue; usb_ids="$usb_ids$(cat "$d/idVendor" 2>/dev/null):$(cat "$d/idProduct" 2>/dev/null) "; done
kv usb_ids "$usb_ids"
dac=no
for d in /sys/bus/usb/devices/*; do
  [ -f "$d/idVendor" ] || continue
  if [ "$(cat "$d/idVendor" 2>/dev/null)" = "0bda" ] && [ "$(cat "$d/idProduct" 2>/dev/null)" = "4baf" ]; then dac=yes; fi
done
kv usb_dac_0bda_4baf "$dac"
kv asound_card_count "$(grep -cE '^ *[0-9]+ \[' /proc/asound/cards 2>/dev/null || echo 0)"
kv asound_cards "$(grep -E '^ *[0-9]+ \[' /proc/asound/cards 2>/dev/null | tr '\n' ';')"
kv snd_usb_audio_driver "$([ -d /sys/bus/usb/drivers/snd-usb-audio ] && echo present || echo absent)"
kv typec_accessory_mode "$(cat /sys/class/typec/port0-partner/accessory_mode 2>/dev/null || echo NA)"
kv audio_conn "$(dumpsys media.audio_policy 2>/dev/null | grep -A4 '^ *Connected devices:' | tr '\n' ' ' | cut -c1-200)"
kv bt_state "$(dumpsys bluetooth_manager 2>/dev/null | grep 'State:' | sed -n '1p')"
kv bt_connection "$(dumpsys bluetooth_manager 2>/dev/null | grep 'ConnectionState:' | sed -n '1p')"
kv bt_active_a2dp "$(dumpsys bluetooth_manager 2>/dev/null | grep 'active_a2dp_devices:' | sed -n '1p')"
kv bt_a2dp_conn "$(dumpsys bluetooth_manager 2>/dev/null | grep 'Connected count:' | sed -n '1p')"
kv keyboard_enabled "$(su -c 'cat /sys/devices/platform/xiaomi_keyboard/xiaomi_keyboard_enabled' 2>/dev/null || echo NA)"
kv hid_devices "$(ls /sys/bus/hid/devices 2>/dev/null | tr '\n' ',')"
kv input_handlers "$(cat /proc/bus/input/devices 2>/dev/null | grep '^H:' | tr '\n' ';')"
kv double_tap "$(cat /sys/touchpanel/double_tap 2>/dev/null || echo NA)"
kv battery_capacity "$(cat /sys/class/power_supply/battery/capacity 2>/dev/null || echo NA)"
kv battery_status "$(cat /sys/class/power_supply/battery/status 2>/dev/null || echo NA)"
kv battery_charge_counter "$(cat /sys/class/power_supply/battery/charge_counter 2>/dev/null || echo NA)"
kv battery_current_now "$(cat /sys/class/power_supply/battery/current_now 2>/dev/null || echo NA)"
kv battery_temp "$(cat /sys/class/power_supply/battery/temp 2>/dev/null || echo NA)"
kv suspend_success "$(cat /sys/power/suspend_stats/success 2>/dev/null || echo NA)"
kv suspend_fail "$(cat /sys/power/suspend_stats/fail 2>/dev/null || echo NA)"
tb=0; tname=none
for z in /sys/class/thermal/thermal_zone*; do
  [ -r "$z/type" ] || continue
  t="$(cat "$z/temp" 2>/dev/null || true)"
  case "$t" in ''|*[!0-9-]*) continue ;; esac
  if [ "$t" -gt "$tb" ]; then tb="$t"; tname="$(cat "$z/type" 2>/dev/null)"; fi
done
kv thermal_max_mc "$tb"
kv thermal_max_zone "$tname"
REMOTE
  local ts rc=0 cmd
  ts="$(date -u +%Y-%m-%dT%H:%M:%SZ)"
  cmd="timeout 25 adb -s $SERIAL shell sh -s < $OUT_DIR/commands/sample.sh"
  timeout 25 adb -s "$SERIAL" shell sh -s < "$OUT_DIR/commands/sample.sh" > "$out" 2>&1
  rc=$?
  if [ "$rc" -ne 0 ]; then err_note "sample failed rc=$rc ($out)"; fi
  log_cmd "$rc" "只读采样快照 $(basename "$out")" "$cmd"
  return 0
}

snap_get() {
  local f="$1" key="$2" v
  v="$(grep -m1 "^${key}=" "$f" 2>/dev/null | cut -d= -f2-)" || true
  printf '%s' "${v:-NA}"
}

# ---------- before/after 目录快照（兼容 analyze-suspend-delta.sh） ----------
snapshot_bundle() {
  local dir="$1"
  capture_to_file "$dir/system.txt" 25 "before/after 系统与休眠/稳定性键值" <<'REMOTE'
kv() { v=$(printf '%s' "$2" | tr '\r\n\t' '   '); printf '%s=%s\n' "$1" "$v"; }
kv ts_utc "$(date -u +%Y-%m-%dT%H:%M:%SZ)"
kv ts_cst "$(date '+%Y-%m-%d %H:%M:%S %Z')"
kv boot_id "$(cat /proc/sys/kernel/random/boot_id 2>/dev/null || echo NA)"
kv uptime "$(cat /proc/uptime 2>/dev/null || echo NA)"
kv wakefulness "$(dumpsys power 2>/dev/null | grep 'mWakefulness=' | sed -n '1p')"
kv hexagonrpcd_state "$(getprop init.svc.vendor.hexagonrpcd-sdsp 2>/dev/null | tr -d '\r')"
kv hexagonrpcd_pid "$(getprop init.svc_debug_pid.vendor.hexagonrpcd-sdsp 2>/dev/null | tr -d '\r')"
kv sensors_hal_state "$(getprop init.svc.vendor.sensors-hal-nabu 2>/dev/null | tr -d '\r')"
kv sensors_hal_pid "$(getprop init.svc_debug_pid.vendor.sensors-hal-nabu 2>/dev/null | tr -d '\r')"
kv tombstones_count "$(su -c 'ls /data/tombstones 2>/dev/null | wc -l' 2>/dev/null || echo NA)"
kv anr_count "$(su -c 'ls /data/anr 2>/dev/null | wc -l' 2>/dev/null || echo NA)"
kv battery_capacity "$(cat /sys/class/power_supply/battery/capacity 2>/dev/null || echo NA)"
kv battery_status "$(cat /sys/class/power_supply/battery/status 2>/dev/null || echo NA)"
kv battery_charge_counter "$(cat /sys/class/power_supply/battery/charge_counter 2>/dev/null || echo NA)"
kv user_rotation "$(settings get system user_rotation 2>/dev/null || echo NA)"
kv accelerometer_rotation "$(settings get system accelerometer_rotation 2>/dev/null || echo NA)"
kv double_tap "$(cat /sys/touchpanel/double_tap 2>/dev/null || echo NA)"
REMOTE

  capture_to_file "$dir/suspend_stats.txt" 20 "before/after suspend_stats 键值" <<'REMOTE'
if [ -d /sys/power/suspend_stats ]; then
  printf 'path=/sys/power/suspend_stats\n'
  for f in /sys/power/suspend_stats/*; do [ -f "$f" ] || continue; printf '%s=%s\n' "$(basename "$f")" "$(cat "$f" 2>/dev/null)"; done
elif [ -r /sys/kernel/debug/suspend_stats ]; then
  printf 'path=/sys/kernel/debug/suspend_stats\n'
  cat /sys/kernel/debug/suspend_stats 2>/dev/null
else
  printf 'path=MISSING\n'
fi
REMOTE

  capture_to_file "$dir/services.txt" 20 "before/after 关键服务状态" <<'REMOTE'
for s in vendor.hexagonrpcd-sdsp vendor.sensors-hal-nabu system_server surfaceflinger audioserver vendor.camera.provider; do
  st="$(getprop init.svc.$s 2>/dev/null | tr -d '\r')"
  pid="$(getprop init.svc_debug_pid.$s 2>/dev/null | tr -d '\r')"
  printf '%s=%s pid=%s\n' "$s" "${st:-NA}" "${pid:-NA}"
done
REMOTE

  capture_to_file "$dir/devices.txt" 20 "before/after 设备节点" <<'REMOTE'
for pair in fastrpc_sdsp:/dev/fastrpc-sdsp fastrpc_cdsp:/dev/fastrpc-cdsp msm_npu:/dev/msm_npu; do
  k="${pair%%:*}"; n="${pair#*:}"
  if [ -e "$n" ]; then printf '%s=present\n' "$k"; else printf '%s=absent\n' "$k"; fi
done
printf 'remoteproc0_state=%s\n' "$(cat /sys/class/remoteproc/remoteproc0/state 2>/dev/null || echo NA)"
REMOTE

  capture_to_file "$dir/dmesg.log" 25 "before/after dmesg 原始输出" <<'REMOTE'
dmesg 2>/dev/null || echo DMESG_FAIL
REMOTE
}

# ---------- 开始观测 ----------
START_UTC="$(date -u +%Y-%m-%dT%H:%M:%SZ)"
printf 'observe-window start=%s label=%s duration=%ss interval=%ss serial=%s out_dir=%s\n' "$START_UTC" "$LABEL" "$DURATION" "$INTERVAL" "$SERIAL" > "$OUT_DIR/meta.txt"
printf 'readonly_notice=本窗口仅被动采集只读快照；不发送按键/触控/设置/开关/音频/相机/RTC/sysfs 写入；听感与触感需人工确认。\n' >> "$OUT_DIR/meta.txt"

# logcat 起点（仅设备只读 date；对远端引号显式包裹，避免 adb shell 拆词）
START_LOGCAT_TS="$(timeout 10 adb -s "$SERIAL" shell "date '+%m-%d %H:%M:%S.000'" 2>> "$ERRORS_LOG" | tr -d '\r\n')" || true
START_LOGCAT_TS_RC=$?
case "$START_LOGCAT_TS" in
  [0-9][0-9]-[0-9][0-9]\ [0-9][0-9]:[0-9][0-9]:[0-9][0-9].[0-9][0-9][0-9]) ;;
  *)
    START_LOGCAT_TS="01-01 00:00:00.000"
    err_note "无法读取合法设备时间，logcat -T 起点退回默认值"
    ;;
esac
log_cmd "$START_LOGCAT_TS_RC" "读取设备时间作为 logcat -T 起点" "timeout 10 adb -s $SERIAL shell \"date '+%m-%d %H:%M:%S.000'\""
printf 'start_logcat_ts=%s\n' "$START_LOGCAT_TS" >> "$OUT_DIR/meta.txt"

# before 快照
snapshot_bundle "$OUT_DIR/before"
capture_sample "$OUT_DIR/samples/sample-000.txt"
cp "$OUT_DIR/samples/sample-000.txt" "$OUT_DIR/before/observe-state.txt" 2>/dev/null || true

TSV="$OUT_DIR/samples.tsv"
printf 'sample\tts_utc\tuptime\tboot_id\twakefulness\tdisplay_state\tsf_active_mode\taccelerometer_rotation\tuser_rotation\tsensors_total\tsensor_ts_last\thex_state\thex_pid\tsensors_hal_state\tfastrpc_sdsp\tusb_ids\tusb_dac_0bda_4baf\tasound_card_count\tasound_cards\tsnd_usb_audio_driver\ttypec_accessory_mode\taudio_conn\tbt_state\tbt_connection\tbt_active_a2dp\tbt_a2dp_conn\tkeyboard_enabled\thid_devices\tinput_handlers\tdouble_tap\tbattery_capacity\tbattery_status\tbattery_charge_counter\tbattery_current_now\tbattery_temp\tsuspend_success\tsuspend_fail\tthermal_max_mc\tthermal_max_zone\n' > "$TSV"

append_sample_row() {
  local n="$1" f="$2"
  {
    printf '%s' "$n"
    for k in ts_utc uptime boot_id wakefulness display_state sf_active_mode accelerometer_rotation user_rotation sensors_total sensor_ts_last hex_state hex_pid sensors_hal_state fastrpc_sdsp usb_ids usb_dac_0bda_4baf asound_card_count asound_cards snd_usb_audio_driver typec_accessory_mode audio_conn bt_state bt_connection bt_active_a2dp bt_a2dp_conn keyboard_enabled hid_devices input_handlers double_tap battery_capacity battery_status battery_charge_counter battery_current_now battery_temp suspend_success suspend_fail thermal_max_mc thermal_max_zone; do
      printf '\t%s' "$(snap_get "$f" "$k")"
    done
    printf '\n'
  } >> "$TSV"
}
append_sample_row "000" "$OUT_DIR/samples/sample-000.txt"

# 初始 dmesg 样本
cp "$OUT_DIR/before/dmesg.log" "$OUT_DIR/dmesg-samples/dmesg-000.log" 2>/dev/null || true

# 起始点 logcat 增量（-T 只读，不清缓冲）
{
  printf '# logcat -d -T %s (progressive snapshots; duplicates expected between polls)\n' "$START_LOGCAT_TS"
} > "$OUT_DIR/logcat-progressive.log"
timeout 15 adb -s "$SERIAL" shell "logcat -d -T '$START_LOGCAT_TS'" > "$OUT_DIR/logcat-progressive.log.tmp" 2>> "$ERRORS_LOG" || err_note "初始 logcat -T 查询失败"
cat "$OUT_DIR/logcat-progressive.log.tmp" >> "$OUT_DIR/logcat-progressive.log" 2>/dev/null || true
rm -f "$OUT_DIR/logcat-progressive.log.tmp"
log_cmd 0 "初始 logcat 增量查询(只读,不清缓冲)" "timeout 15 adb -s $SERIAL shell \"logcat -d -T '$START_LOGCAT_TS'\""

HOST_START="$(date +%s)"
DEADLINE=$((HOST_START + DURATION))
IDX=1
POLL_FAILS=0

while :; do
  NOW="$(date +%s)"
  REM=$((DEADLINE - NOW))
  if [ "$REM" -le 0 ]; then break; fi
  SLEEP_FOR="$INTERVAL"
  if [ "$SLEEP_FOR" -gt "$REM" ]; then SLEEP_FOR="$REM"; fi
  sleep "$SLEEP_FOR"
  N="$(printf '%03d' "$IDX")"
  SAMPLE_FILE="$OUT_DIR/samples/sample-$N.txt"
  capture_sample "$SAMPLE_FILE"
  if ! grep -q '^boot_id=' "$SAMPLE_FILE" 2>/dev/null; then
    POLL_FAILS=$((POLL_FAILS + 1))
    err_note "sample $N 无有效输出（可能 adb 短断）"
  fi
  append_sample_row "$N" "$SAMPLE_FILE"

  # dmesg 只读快照（保存每轮；同时便于断线时仍留证据）
  timeout 15 adb -s "$SERIAL" shell dmesg > "$OUT_DIR/dmesg-samples/dmesg-$N.log.tmp" 2>> "$ERRORS_LOG" || { err_note "dmesg 采样 $N 失败"; }
  if [ -s "$OUT_DIR/dmesg-samples/dmesg-$N.log.tmp" ]; then mv "$OUT_DIR/dmesg-samples/dmesg-$N.log.tmp" "$OUT_DIR/dmesg-samples/dmesg-$N.log"; else rm -f "$OUT_DIR/dmesg-samples/dmesg-$N.log.tmp"; fi
  log_cmd 0 "dmesg 只读快照 $N" "timeout 15 adb -s $SERIAL shell dmesg"

  # 周期性 logcat 增量（-T 从起点，避免漏抓；最终以结束时权威 delta 计数）
  timeout 15 adb -s "$SERIAL" shell "logcat -d -T '$START_LOGCAT_TS'" > "$OUT_DIR/logcat-progressive.log.tmp" 2>> "$ERRORS_LOG" || err_note "logcat 增量查询 $N 失败"
  if [ -s "$OUT_DIR/logcat-progressive.log.tmp" ]; then
    printf '\n=== poll %s utc=%s ===\n' "$N" "$(date -u +%Y-%m-%dT%H:%M:%SZ)" >> "$OUT_DIR/logcat-progressive.log"
    cat "$OUT_DIR/logcat-progressive.log.tmp" >> "$OUT_DIR/logcat-progressive.log"
  fi
  rm -f "$OUT_DIR/logcat-progressive.log.tmp"
  log_cmd 0 "logcat 增量查询(只读) $N" "timeout 15 adb -s $SERIAL shell \"logcat -d -T '$START_LOGCAT_TS'\""
  IDX=$((IDX + 1))
done

# 最终采样
FINAL_IDX="$(printf '%03d' "$IDX")"
capture_sample "$OUT_DIR/samples/sample-$FINAL_IDX.txt"
if ! grep -q '^boot_id=' "$OUT_DIR/samples/sample-$FINAL_IDX.txt" 2>/dev/null; then
  POLL_FAILS=$((POLL_FAILS + 1)); err_note "最终 sample $FINAL_IDX 无有效输出"
fi
append_sample_row "$FINAL_IDX" "$OUT_DIR/samples/sample-$FINAL_IDX.txt"

# after 快照
snapshot_bundle "$OUT_DIR/after"
cp "$OUT_DIR/samples/sample-$FINAL_IDX.txt" "$OUT_DIR/after/observe-state.txt" 2>/dev/null || true
cp "$OUT_DIR/after/dmesg.log" "$OUT_DIR/dmesg-samples/dmesg-final.log" 2>/dev/null || true

# 结束时权威 logcat 增量（单次查询，无重复）
{
  printf '# authoritative delta: logcat -d -T %s\n' "$START_LOGCAT_TS"
} > "$OUT_DIR/logcat-delta.log"
timeout 20 adb -s "$SERIAL" shell "logcat -d -T '$START_LOGCAT_TS'" > "$OUT_DIR/logcat-delta.log.tmp" 2>> "$ERRORS_LOG" || err_note "权威 logcat -T 查询失败"
if [ -s "$OUT_DIR/logcat-delta.log.tmp" ]; then cat "$OUT_DIR/logcat-delta.log.tmp" >> "$OUT_DIR/logcat-delta.log"; fi
rm -f "$OUT_DIR/logcat-delta.log.tmp"
log_cmd 0 "结束时权威 logcat 增量查询(只读,不清缓冲)" "timeout 20 adb -s $SERIAL shell \"logcat -d -T '$START_LOGCAT_TS'\""

# 结束时完整 logcat（仅本地保留原始证据）
timeout 20 adb -s "$SERIAL" shell logcat -d > "$OUT_DIR/logcat-full-at-end.log" 2>> "$ERRORS_LOG" || err_note "结束时完整 logcat 查询失败"
log_cmd 0 "结束时完整 logcat 只读快照" "timeout 20 adb -s $SERIAL shell logcat -d"

# dmesg 前后 diff
diff -u "$OUT_DIR/before/dmesg.log" "$OUT_DIR/after/dmesg.log" > "$OUT_DIR/dmesg-diff.txt" 2>/dev/null || true

count_pat() {
  local file="$1" pat="$2"
  grep -cE "$pat" "$file" 2>/dev/null || true
}
kv_of() {
  local file="$1" key="$2" v
  v="$(grep -m1 "^${key}=" "$file" 2>/dev/null | cut -d= -f2-)" || true
  printf '%s' "${v:-NA}"
}
dmesg_count() {
  local file="$1" pat="$2"
  grep -cE "$pat" "$file" 2>/dev/null || true
}

delta_or_na() {
  case "$1:$2" in
    *[!0-9:-]*) printf 'NA' ;;
    *) printf '%s' "$(( $2 - $1 ))" ;;
  esac
}

SUCCESS_B="$(kv_of "$OUT_DIR/before/suspend_stats.txt" success)"
SUCCESS_A="$(kv_of "$OUT_DIR/after/suspend_stats.txt" success)"
FAIL_B="$(kv_of "$OUT_DIR/before/suspend_stats.txt" fail)"
FAIL_A="$(kv_of "$OUT_DIR/after/suspend_stats.txt" fail)"
TOMB_B="$(kv_of "$OUT_DIR/before/system.txt" tombstones_count)"
TOMB_A="$(kv_of "$OUT_DIR/after/system.txt" tombstones_count)"
BOOT_B="$(kv_of "$OUT_DIR/before/system.txt" boot_id)"
BOOT_A="$(kv_of "$OUT_DIR/after/system.txt" boot_id)"

# 提取样本变化
FIRST_SAMPLE="$OUT_DIR/samples/sample-000.txt"
LAST_SAMPLE="$OUT_DIR/samples/sample-$FINAL_IDX.txt"
ROT_SEQ="$(awk -F'\t' 'NR>1{print $9}' "$TSV" | awk '!seen[$0]++' | tr '\n' ' ')"
WAKE_SEQ="$(awk -F'\t' 'NR>1{print $5}' "$TSV" | awk '!seen[$0]++' | tr '\n' ' ')"
DISPLAY_STATE_SEQ="$(awk -F'\t' 'NR>1{print $6}' "$TSV" | awk '!seen[$0]++' | tr '\n' ' ')"
SF_SEQ="$(awk -F'\t' 'NR>1{print $7}' "$TSV" | awk '!seen[$0]++' | tr '\n' ' ')"
USB_SEQ="$(awk -F'\t' 'NR>1{print $16}' "$TSV" | awk '!seen[$0]++' | tr '\n' '|')"
asound_seq="$(awk -F'\t' 'NR>1{print $19}' "$TSV" | awk '!seen[$0]++' | tr '\n' '|')"
bt_seq="$(awk -F'\t' 'NR>1{print $23 " / " $24 " / " $25 " / " $26}' "$TSV" | awk '!seen[$0]++' | tr '\n' '|')"
kb_seq="$(awk -F'\t' 'NR>1{print $27 " / " $28}' "$TSV" | awk '!seen[$0]++' | tr '\n' '|')"
sensor_first_ts="$(awk -F'\t' 'NR==2{print $11}' "$TSV")"
sensor_last_ts="$(awk -F'\t' 'END{print $11}' "$TSV")"
max_thermal="$(awk -F'\t' 'NR>1{if($38+0>m)m=$38+0} END{print m+0}' "$TSV")"

# logcat 关键词计数（权威增量）
lc_total="$(wc -l < "$OUT_DIR/logcat-delta.log" 2>/dev/null | tr -d ' ')"
lc_apm="$(count_pat "$OUT_DIR/logcat-delta.log" 'APM failed to make available device')"
lc_dac="$(count_pat "$OUT_DIR/logcat-delta.log" '0bda|4baf|USB Audio|snd-usb-audio')"
lc_dt2w="$(count_pat "$OUT_DIR/logcat-delta.log" 'double tap|double_tap|doubletap|touch wakeup|wakeup gesture')"
lc_kb="$(count_pat "$OUT_DIR/logcat-delta.log" '3206|MiKB|xiaomi_keyboard|xiaomi-keyboard|Xiaomi Keyboard|lid_behavior|LidSwitch')"
lc_bt="$(count_pat "$OUT_DIR/logcat-delta.log" 'A2DP|a2dp|BluetoothA2dp|BluetoothHeadset')"
lc_wifi="$(count_pat "$OUT_DIR/logcat-delta.log" 'acquire_supported_features Error:-3|logger Error -3|Nl80211Native')"
lc_fatal="$(count_pat "$OUT_DIR/logcat-delta.log" 'FATAL EXCEPTION|ANR in |Watchdog.*killing')"
lc_sensors="$(count_pat "$OUT_DIR/logcat-delta.log" 'NabuSensors|NabuSsc|SSC rediscovery')"

dm_transfer_b="$(dmesg_count "$OUT_DIR/before/dmesg.log" 'Transfer while suspended')"
dm_transfer_a="$(dmesg_count "$OUT_DIR/after/dmesg.log" 'Transfer while suspended')"
dm_wake_b="$(dmesg_count "$OUT_DIR/before/dmesg.log" 'wakealarm.*fd.*failed|wakealarm fd failed')"
dm_wake_a="$(dmesg_count "$OUT_DIR/after/dmesg.log" 'wakealarm.*fd.*failed|wakealarm fd failed')"
dm_m22_b="$(dmesg_count "$OUT_DIR/before/dmesg.log" 'Assign memory protection call failed -22')"
dm_m22_a="$(dmesg_count "$OUT_DIR/after/dmesg.log" 'Assign memory protection call failed -22')"
dm_dt2w_b="$(dmesg_count "$OUT_DIR/before/dmesg.log" 'double tap|touch wakeup')"
dm_dt2w_a="$(dmesg_count "$OUT_DIR/after/dmesg.log" 'double tap|touch wakeup')"
dm_kb_b="$(dmesg_count "$OUT_DIR/before/dmesg.log" 'MiKB|xiaomi_keyboard|xiaomi-keyboard')"
dm_kb_a="$(dmesg_count "$OUT_DIR/after/dmesg.log" 'MiKB|xiaomi_keyboard|xiaomi-keyboard')"

{
  printf '# 被动只读观测窗口摘要\n'
  printf 'label=%s\n' "$LABEL"
  printf 'serial=%s\n' "$SERIAL"
  printf 'out_dir=%s\n' "$OUT_DIR"
  printf 'start_utc=%s\n' "$START_UTC"
  printf 'end_utc=%s\n' "$(date -u +%Y-%m-%dT%H:%M:%SZ)"
  printf 'duration_sec=%s interval_sec=%s samples=%s poll_failures=%s\n' "$DURATION" "$INTERVAL" "$((IDX + 1))" "$POLL_FAILS"
  printf '\n## 前后关键差异\n'
  printf 'boot_id: before=%s after=%s same=%s\n' "$BOOT_B" "$BOOT_A" "$([ "$BOOT_B" = "$BOOT_A" ] && echo yes || echo no)"
  printf 'rotation_sequence=%s\n' "${ROT_SEQ:-NA}"
  printf 'wakefulness_sequence=%s\n' "${WAKE_SEQ:-NA}"
  printf 'display_state_sequence=%s\n' "${DISPLAY_STATE_SEQ:-NA}"
  printf 'sf_active_mode_sequence=%s\n' "${SF_SEQ:-NA}"
  printf 'display_rotation initial=%s final=%s accelerometer_rotation=%s\n' "$(snap_get "$FIRST_SAMPLE" user_rotation)" "$(snap_get "$LAST_SAMPLE" user_rotation)" "$(snap_get "$LAST_SAMPLE" accelerometer_rotation)"
  printf 'sensors total initial=%s final=%s last_ts=%s -> %s (advanced=%s)\n' "$(snap_get "$FIRST_SAMPLE" sensors_total)" "$(snap_get "$LAST_SAMPLE" sensors_total)" "$sensor_first_ts" "$sensor_last_ts" "$([ "$sensor_first_ts" != "$sensor_last_ts" ] && echo yes || echo no)"
  printf 'slpi: hex_state=%s/%s sensors_hal=%s fastrpc_sdsp=%s\n' "$(snap_get "$FIRST_SAMPLE" hex_state)" "$(snap_get "$LAST_SAMPLE" hex_state)" "$(snap_get "$LAST_SAMPLE" sensors_hal_state)" "$(snap_get "$LAST_SAMPLE" fastrpc_sdsp)"
  printf 'usb_ids sequence=%s\n' "${USB_SEQ:-NA}"
  printf 'usb_dac_0bda_4baf initial=%s final=%s\n' "$(snap_get "$FIRST_SAMPLE" usb_dac_0bda_4baf)" "$(snap_get "$LAST_SAMPLE" usb_dac_0bda_4baf)"
  printf 'asound_cards sequence=%s\n' "${asound_seq:-NA}"
  printf 'audio_connected final=%s\n' "$(snap_get "$LAST_SAMPLE" audio_conn)"
  printf 'bluetooth sequence=%s\n' "${bt_seq:-NA}"
  printf 'bt_a2dp_active final=%s bt_connected_count final=%s\n' "$(snap_get "$LAST_SAMPLE" bt_active_a2dp)" "$(snap_get "$LAST_SAMPLE" bt_a2dp_conn)"
  printf 'keyboard sequence=%s\n' "${kb_seq:-NA}"
  printf 'double_tap initial=%s final=%s\n' "$(snap_get "$FIRST_SAMPLE" double_tap)" "$(snap_get "$LAST_SAMPLE" double_tap)"
  printf 'battery initial=%s%%/%s/%s final=%s%%/%s/%s temp_final=%s\n' "$(snap_get "$FIRST_SAMPLE" battery_capacity)" "$(snap_get "$FIRST_SAMPLE" battery_status)" "$(snap_get "$FIRST_SAMPLE" battery_charge_counter)" "$(snap_get "$LAST_SAMPLE" battery_capacity)" "$(snap_get "$LAST_SAMPLE" battery_status)" "$(snap_get "$LAST_SAMPLE" battery_charge_counter)" "$(snap_get "$LAST_SAMPLE" battery_temp)"
  printf 'suspend success %s -> %s (delta=%s) fail %s -> %s (delta=%s)\n' "$SUCCESS_B" "$SUCCESS_A" "$(delta_or_na "$SUCCESS_B" "$SUCCESS_A")" "$FAIL_B" "$FAIL_A" "$(delta_or_na "$FAIL_B" "$FAIL_A")"
  printf 'tombstones %s -> %s delta=%s anr %s -> %s\n' "$TOMB_B" "$TOMB_A" "$(delta_or_na "$TOMB_B" "$TOMB_A")" "$(kv_of "$OUT_DIR/before/system.txt" anr_count)" "$(kv_of "$OUT_DIR/after/system.txt" anr_count)"
  printf 'thermal_max_across_samples=%s mC\n' "$max_thermal"
  printf '\n## dmesg 增量关键词（before -> after, delta）\n'
  printf 'Transfer while suspended: %s -> %s (delta=%s)\n' "$dm_transfer_b" "$dm_transfer_a" "$(delta_or_na "$dm_transfer_b" "$dm_transfer_a")"
  printf 'wakealarm fd failed: %s -> %s (delta=%s)\n' "$dm_wake_b" "$dm_wake_a" "$(delta_or_na "$dm_wake_b" "$dm_wake_a")"
  printf 'Assign memory protection call failed -22: %s -> %s (delta=%s)\n' "$dm_m22_b" "$dm_m22_a" "$(delta_or_na "$dm_m22_b" "$dm_m22_a")"
  printf 'double tap / touch wakeup: %s -> %s (delta=%s)\n' "$dm_dt2w_b" "$dm_dt2w_a" "$(delta_or_na "$dm_dt2w_b" "$dm_dt2w_a")"
  printf 'MiKB / xiaomi_keyboard: %s -> %s (delta=%s)\n' "$dm_kb_b" "$dm_kb_a" "$(delta_or_na "$dm_kb_b" "$dm_kb_a")"
  printf '\n## logcat 增量关键词计数（权威 delta: %s 行）\n' "$lc_total"
  printf 'APM failed to make available device=%s\n' "$lc_apm"
  printf '0bda/4baf/USB Audio/snd-usb-audio=%s\n' "$lc_dac"
  printf 'double tap/touch wakeup gesture=%s\n' "$lc_dt2w"
  printf '3206/MiKB/xiaomi_keyboard/lid=%s\n' "$lc_kb"
  printf 'A2DP/BluetoothA2dp/BluetoothHeadset=%s\n' "$lc_bt"
  printf 'WLAN err3/Nl80211Native=%s\n' "$lc_wifi"
  printf 'fatal/ANR/Watchdog=%s\n' "$lc_fatal"
  printf 'NabuSensors/NabuSsc=%s\n' "$lc_sensors"
  printf '\n## 误差/缺失记录\n'
  printf 'errors_count=%s\n' "$(wc -l < "$ERRORS_LOG" 2>/dev/null | tr -d ' ')"
  sed -n '1,30p' "$ERRORS_LOG" 2>/dev/null || true
  printf '\n## 人工必须确认（脚本无法代替）\n'
  printf -- '- 触控/手写笔在 60/120Hz 的手感、是否断触/闪烁/同步异常\n'
  printf -- '- 数字 USB 小尾巴/模拟耳机/蓝牙耳机/四扬声器的实际听感、录音与音量\n'
  printf -- '- 灭屏物理双击是否真的点亮、键盘盖实体按键/触控板/合盖断电与开盖唤醒\n'
  printf -- '- B8 休眠是否由用户手动触发并成功唤醒；B10 SLPI 重发现是否按受控流程执行\n'
  printf '\n## 兼容 B8 分析\n'
  printf '可运行: analyze-suspend-delta.sh %s/before %s/after\n' "$OUT_DIR" "$OUT_DIR"
  printf '原始证据: samples.tsv, samples/, dmesg-samples/, logcat-delta.log, logcat-full-at-end.log, commands.log, errors.log\n'
} > "$OUT_DIR/summary.txt"

printf 'OK: 观测窗口完成\n'
printf 'OUT_DIR=%s\n' "$OUT_DIR"
printf 'SUMMARY=%s\n' "$OUT_DIR/summary.txt"
if [ -f "$ERRORS_LOG" ] && [ -s "$ERRORS_LOG" ]; then
  printf 'ERRORS=%s (见 %s)\n' "$(wc -l < "$ERRORS_LOG" | tr -d ' ')" "$ERRORS_LOG"
fi
exit 0
