#!/usr/bin/env bash
# S110 待修复清单 B 组场景 + A12/A13/A14/A4 只读前置盘点。
# 设计原则：
#   - 只在本机运行；所有设备访问统一走 adb -s <serial> shell sh -s 的只读脚本。
#   - 不发送任何按键、触控、属性/设置/系统服务/驱动/sysfs 写命令，不清日志缓冲。
#   - 任一采集段失败只记录 rc/MISSING 并继续，不因单项失败中止整体。
#   - 输出目录默认 /home/qtx/s110-work/scenario-results/<UTC 时间戳>。
set -u

SERIAL="${ADB_SERIAL:-2d3c290a}"
OUT_DIR=""
ONLY=""
ALL_SCENARIOS=(B1 B3 B4 B5 B6 B7 B8 B9 B10 B11)
ARCHIVE_S7="/home/qtx/nabu-ack73/reports/bringup/runtime/S7"

usage() {
  cat <<'EOF'
用法: preflight-readonly.sh [--serial <id>] [--out-dir <dir>] [--only B1,B8,B10]
说明:
  默认采集全部前置基线并生成全部 B1/B3/B4/B5/B6/B7/B8/B9/B10/B11 只读检查段。
  --only 用逗号选择要展开的 B 项检查（仍采集公共基线并生成 summary.txt）。
  --out-dir 默认 /home/qtx/s110-work/scenario-results/<UTC 时间戳>。
  脚本完全只读，不执行旋转/休眠/压测/相机/音频/蓝牙/键盘操作。
EOF
}

while [ "$#" -gt 0 ]; do
  case "$1" in
    --serial) SERIAL="${2:?missing serial}"; shift 2 ;;
    --out-dir) OUT_DIR="${2:?missing out-dir}"; shift 2 ;;
    --only) ONLY="${2:?missing only list}"; shift 2 ;;
    -h|--help) usage; exit 0 ;;
    *) printf '未知参数: %s\n' "$1" >&2; usage >&2; exit 2 ;;
  esac
done

if [ -z "$OUT_DIR" ]; then
  OUT_DIR="/home/qtx/s110-work/scenario-results/$(date -u +%Y%m%d-%H%M%SZ)"
fi

if [ -n "$ONLY" ]; then
  case "$ONLY" in
    all) ONLY="" ;;
  esac
fi

SELECTED=" "
if [ -z "$ONLY" ]; then
  SELECTED=" ${ALL_SCENARIOS[*]} "
else
  IFS=',' read -r -a req <<< "$ONLY"
  for item in "${req[@]}"; do
    item="$(printf '%s' "$item" | tr -d '[:space:]' | tr '[:lower:]' '[:upper:]')"
    [ -n "$item" ] || continue
    found=0
    for s in "${ALL_SCENARIOS[@]}"; do
      if [ "$item" = "$s" ]; then found=1; break; fi
    done
    if [ "$found" -ne 1 ]; then
      printf '无效 --only 项: %s（允许: %s）\n' "$item" "${ALL_SCENARIOS[*]}" >&2
      exit 2
    fi
    SELECTED="${SELECTED}${item} "
  done
fi

is_selected() {
  case "$SELECTED" in
    *" $1 "*) return 0 ;;
    *) return 1 ;;
  esac
}

mkdir -p "$OUT_DIR/commands" || { printf '无法创建输出目录: %s\n' "$OUT_DIR" >&2; exit 2; }
OUT_DIR="$(cd "$OUT_DIR" && pwd)"
CMDS_TSV="$OUT_DIR/commands.tsv"
printf 'seq\tfile\tcollected_utc\ttransport\trc\tstatus\tdescription\tcommand\n' > "$CMDS_TSV"
SEQ=0
MISSING=()

record_row() {
  local file="$1" ts="$2" transport="$3" rc="$4" status="$5" desc="$6" cmd="$7"
  SEQ=$((SEQ + 1))
  printf '%s\t%s\t%s\t%s\t%s\t%s\t%s\t%s\n' "$SEQ" "$file" "$ts" "$transport" "$rc" "$status" "$desc" "$cmd" >> "$CMDS_TSV"
}

collect() {
  local name="$1" tmo="$2" desc="$3"
  local script="$OUT_DIR/commands/$name.sh"
  local out="$OUT_DIR/$name"
  local raw="$OUT_DIR/$name.raw"
  local ts cmd rc=0 status
  cat > "$script"
  ts="$(date -u +%Y-%m-%dT%H:%M:%SZ)"
  cmd="timeout $tmo adb -s $SERIAL shell sh -s < $script"
  {
    printf '# file=%s\n# collected_utc=%s\n# serial=%s\n# command=%s\n' "$name" "$ts" "$SERIAL" "$cmd"
  } > "$out"
  timeout "$tmo" adb -s "$SERIAL" shell sh -s < "$script" > "$raw" 2>&1
  rc=$?
  cat "$raw" >> "$out"
  printf '# rc=%s\n' "$rc" >> "$out"
  rm -f "$raw"
  status="OK"
  if [ "$rc" -ne 0 ]; then
    status="MISSING"
    MISSING+=("$name rc=$rc")
  fi
  record_row "$name" "$ts" "adb-shell" "$rc" "$status" "$desc" "$cmd"
}

local_section_begin() {
  local file="$1" desc="$2"
  local ts
  ts="$(date -u +%Y-%m-%dT%H:%M:%SZ)"
  printf '# file=%s\n# collected_utc=%s\n# transport=local-host-readonly\n# description=%s\n' "$file" "$ts" "$desc" > "$OUT_DIR/$file"
  record_row "$file" "$ts" "local" "0" "OK" "$desc" "local read-only checks"
}

if ! command -v adb >/dev/null 2>&1; then
  printf 'ERROR: 本机未找到 adb，无法执行只读采集。\n' >&2
  exit 2
fi

STATE_OUT="$OUT_DIR/00-adb-state.txt"
STATE_TS="$(date -u +%Y-%m-%dT%H:%M:%SZ)"
STATE_RC=0
STATE_VAL="$(timeout 15 adb -s "$SERIAL" get-state 2>&1)" || STATE_RC=$?
{
  printf '# file=00-adb-state.txt\n# collected_utc=%s\n# serial=%s\n# command=timeout 15 adb -s %s get-state\n' "$STATE_TS" "$SERIAL" "$SERIAL"
  printf 'state=%s\nrc=%s\n' "$STATE_VAL" "$STATE_RC"
} > "$STATE_OUT"
STATE_STATUS="OK"
if [ "$STATE_RC" -ne 0 ]; then STATE_STATUS="MISSING"; MISSING+=("00-adb-state.txt rc=$STATE_RC"); fi
record_row "00-adb-state.txt" "$STATE_TS" "adb" "$STATE_RC" "$STATE_STATUS" "检查指定设备在线状态" "timeout 15 adb -s $SERIAL get-state"

if [ "$STATE_RC" -ne 0 ] || [ "$(printf '%s' "$STATE_VAL" | tr -d '\r\n')" != "device" ]; then
  {
    printf '# S110 只读前置盘点结果\n'
    printf 'serial=%s\n' "$SERIAL"
    printf 'out_dir=%s\n' "$OUT_DIR"
    printf 'adb_state=%s (rc=%s)\n' "$(printf '%s' "$STATE_VAL" | tr '\r\n' ' ')" "$STATE_RC"
    printf 'RESULT=ABORT\n'
    printf '说明: 设备未处于在线 device 状态；未继续执行只读采集。\n'
  } > "$OUT_DIR/summary.txt"
  printf 'ERROR: 设备 %s 不在线（get-state=%s rc=%s），未采集。输出: %s\n' "$SERIAL" "$STATE_VAL" "$STATE_RC" "$OUT_DIR" >&2
  exit 2
fi

# ---------- 1. 系统与运行态 ----------
collect "05-system.txt" 30 "系统/内核/槽位/SELinux/时间基线（只读）" <<'REMOTE'
printf 'ts_utc=%s\n' "$(date -u +%Y-%m-%dT%H:%M:%SZ)"
printf 'ts_cst=%s\n' "$(date '+%Y-%m-%d %H:%M:%S %Z')"
printf 'boot_id=%s\n' "$(cat /proc/sys/kernel/random/boot_id 2>/dev/null || echo NA)"
printf 'uname=%s\n' "$(uname -a 2>/dev/null || echo NA)"
printf 'kernel_release=%s\n' "$(uname -r 2>/dev/null || echo NA)"
printf 'uptime=%s\n' "$(cat /proc/uptime 2>/dev/null || echo NA)"
printf 'loadavg=%s\n' "$(cat /proc/loadavg 2>/dev/null || echo NA)"
printf 'slot=%s\n' "$(getprop ro.boot.slot_suffix 2>/dev/null | tr -d '\r' || echo NA)"
printf 'boot_completed=%s\n' "$(getprop sys.boot_completed 2>/dev/null | tr -d '\r' || echo NA)"
printf 'selinux=%s\n' "$(getenforce 2>/dev/null || echo NA)"
printf 'hardware_camera=%s\n' "$(getprop ro.hardware.camera 2>/dev/null | tr -d '\r' || echo NA)"
printf 'timezone=%s\n' "$(getprop persist.sys.timezone 2>/dev/null | tr -d '\r' || echo NA)"
printf 'build_fingerprint=%s\n' "$(getprop ro.build.fingerprint 2>/dev/null | tr -d '\r' || echo NA)"
printf 'ksu_su=%s\n' "$(su -c id 2>&1 | head -n 1 || echo NA)"
REMOTE

# ---------- 2. 电源/充电/BCL ----------
collect "10-power.txt" 35 "电源、充电器、USB PD/Type-C、BCL 热区（只读）" <<'REMOTE'
echo '=== power_supply ==='
for d in /sys/class/power_supply/*; do
  [ -d "$d" ] || continue
  printf '## %s\n' "$(basename "$d")"
  for f in type status online capacity charge_counter health temp voltage_now current_now current_max voltage_max voltage_min constant_charge_current_max constant_charge_voltage input_current_limit present usb_type model_name design_capacity charge_full; do
    if [ -r "$d/$f" ]; then printf '%s=%s\n' "$f" "$(cat "$d/$f" 2>/dev/null)"; fi
  done
done
echo '=== dumpsys battery ==='
dumpsys battery 2>/dev/null || echo DUMPSYS_BATTERY_FAIL
echo '=== typec/usb roles ==='
for f in /sys/class/typec/port0/data_role /sys/class/typec/port0/power_role /sys/class/usb_role/*/role /sys/class/typec/port0-partner/accessory_mode /sys/class/typec/port0-partner/supports_usb_power_delivery; do
  [ -f "$f" ] && printf '%s=%s\n' "$f" "$(cat "$f" 2>/dev/null)"
done
echo '=== dumpsys usb (key lines) ==='
dumpsys usb 2>/dev/null | grep -E 'configured=|host_connected=|source_power=|sink_power=|usb_charging=|audio_accessory_connected=|kernel_state=|connected=|current_mode=|power_role=|data_role=|is_simulation_active=|can_change_|port_name=|num_connects=' | head -n 40 || true
REMOTE

# ---------- 3. USB/音频/输入设备 ----------
collect "15-usb-audio.txt" 35 "USB 设备、ALSA 卡、音频策略模块、Codec/I2C、evdev/键盘盖/HID（只读）" <<'REMOTE'
echo '=== usb devices (VID:PID product) ==='
for d in /sys/bus/usb/devices/*; do
  [ -f "$d/idVendor" ] || continue
  printf '%s idVendor=%s idProduct=%s product=%s manufacturer=%s\n' \
    "$(basename "$d")" "$(cat "$d/idVendor" 2>/dev/null)" "$(cat "$d/idProduct" 2>/dev/null)" \
    "$(cat "$d/product" 2>/dev/null || echo NA)" "$(cat "$d/manufacturer" 2>/dev/null || echo NA)"
done
if [ -d /sys/bus/usb/drivers/snd-usb-audio ]; then echo 'snd-usb-audio_driver=present'; else echo 'snd-usb-audio_driver=absent'; fi
echo '=== /proc/asound/cards ==='
cat /proc/asound/cards 2>/dev/null || echo NA
echo '=== /proc/asound/card*/pcm*/info (summary) ==='
for f in /proc/asound/card*/pcm*/info; do
  [ -r "$f" ] || continue
  printf '## %s\n' "$f"
  grep -E '^(card|device|stream|subdevice):' "$f" 2>/dev/null || true
done
echo '=== i2c devices (audio/codec/charger/backlight) ==='
for d in /sys/bus/i2c/devices/*; do
  [ -f "$d/name" ] || continue
  printf '%s=%s\n' "$(basename "$d")" "$(cat "$d/name" 2>/dev/null)"
done
echo '=== typec partner ==='
for f in /sys/class/typec/port0-partner/*; do
  [ -f "$f" ] && printf '%s=%s\n' "$(basename "$f")" "$(cat "$f" 2>/dev/null)"
done
echo '=== audio policy modules ==='
dumpsys media.audio_policy 2>/dev/null | grep -E 'Hardware modules|Handle: [0-9]+; "(primary|usb|bluetooth|r_submix)"|"a2dp output"|"usb_device output"|"USB Headset Out"|"usb_accessory output"|"Wired Headset"' | head -n 40 || true
echo '=== audio connected devices ==='
dumpsys audio 2>/dev/null | grep -A4 -E '^    Connected devices:|^    APM Connected device:' | head -n 20 || true
echo '=== evdev devices ==='
cat /proc/bus/input/devices 2>/dev/null | grep -E '^(N:|H:)' | head -n 80 || echo NA
echo '=== switch/hid/hidraw ==='
ls /sys/class/switch 2>/dev/null || echo no-switch
ls /sys/bus/hid/devices 2>/dev/null || echo no-hid-devices
ls -l /dev/hidraw* 2>/dev/null || echo no-hidraw
echo '=== keyboard cover sysfs/irq (read-only) ==='
su -c 'cat /sys/devices/platform/xiaomi_keyboard/xiaomi_keyboard_enabled 2>/dev/null; echo' 2>/dev/null || echo 'xiaomi_keyboard_enabled_read_failed'
grep -iE 'MiKB|Hall Effect' /proc/interrupts 2>/dev/null || echo 'irq_lines_absent'
echo '=== touchpanel sysfs (read-only) ==='
ls -l /sys/touchpanel 2>/dev/null || echo 'touchpanel_sysfs_absent'
for f in double_tap fod_status game_mode pen pen_gen2_force; do
  printf '%s=%s\n' "$f" "$(cat /sys/touchpanel/$f 2>/dev/null || echo NA)"
done
echo '=== keyboard/lid settings (get only) ==='
for k in lid_behavior show_ime_with_hard_keyboard keyboard_vibration_enabled; do
  printf 'settings_%s=%s\n' "$k" "$(settings get secure "$k" 2>/dev/null || settings get system "$k" 2>/dev/null || echo NA)"
done
REMOTE

# ---------- 4. 蓝牙 ----------
collect "20-bluetooth.txt" 35 "蓝牙状态、已配对/已连接、A2DP offload 属性与策略（只读）" <<'REMOTE'
printf 'ro.bluetooth.a2dp_offload.supported=%s\n' "$(getprop ro.bluetooth.a2dp_offload.supported 2>/dev/null | tr -d '\r')"
printf 'vendor.audio.feature.a2dp_offload.enable=%s\n' "$(getprop vendor.audio.feature.a2dp_offload.enable 2>/dev/null | tr -d '\r')"
printf 'persist.bluetooth.a2dp_offload.disabled=%s\n' "$(getprop persist.bluetooth.a2dp_offload.disabled 2>/dev/null | tr -d '\r')"
echo '=== dumpsys bluetooth_manager (filtered) ==='
dumpsys bluetooth_manager 2>/dev/null | grep -E 'Bluetooth Status|State:|Address:|ConnectionState:|MaxConnectedAudioDevices|A2dpOffloadEnabled|Bonded devices:|LILY|Connected count:|active_a2dp_devices:|A2DP Source State|A2DP Sink State|Profile: A2dpService|mA2dpOffloadEnabled|A2DP Settings|optional_codecs_enabled|mState:' | head -n 80 || echo BLUETOOTH_DUMP_FAIL
REMOTE

# ---------- 5. Wi-Fi ----------
collect "25-wifi.txt" 30 "Wi-Fi STA 当前连接、RSSI、频段、链路速率与路由（只读）" <<'REMOTE'
echo '=== dumpsys wifi (filtered) ==='
dumpsys wifi 2>/dev/null | grep -E 'Wi-Fi is|mWifiInfo SSID|mWifiInfo|mNetworkInfo|SSID: "' | head -n 25 || echo WIFI_DUMP_FAIL
echo '=== ip addr wlan0 ==='
ip addr show wlan0 2>/dev/null | head -n 15 || echo NO_WLAN0
echo '=== ip route ==='
ip route show 2>/dev/null | head -n 10 || true
echo '=== iw link ==='
if command -v iw >/dev/null 2>&1; then iw dev wlan0 link 2>/dev/null | head -n 20 || true; else echo 'iw_absent'; fi
REMOTE

# ---------- 6. 显示/刷新率/旋转/亮度 ----------
collect "30-display.txt" 30 "SurfaceFlinger activeMode、Display supportedModes、旋转/刷新率设置（只读）" <<'REMOTE'
echo '=== SurfaceFlinger activeMode ==='
dumpsys SurfaceFlinger 2>/dev/null | grep -E 'activeMode=' | head -n 5 || true
echo '=== dumpsys display (filtered) ==='
dumpsys display 2>/dev/null | grep -E 'DisplayDeviceInfo|supportedModes \[|mActiveModeId=|mDefaultModeId=|mState=|rotation [0-9]|mUserRotation' | head -n 15 || true
echo '=== DRM modes ==='
for f in /sys/class/drm/card*-DSI-*/modes /sys/class/drm/card*-eDP-*/modes; do
  [ -r "$f" ] || continue
  printf '## %s\n' "$f"
  cat "$f" 2>/dev/null | head -n 10
done
echo '=== power wakefulness ==='
dumpsys power 2>/dev/null | grep -E 'mWakefulness=|mHoldingWakeLockSuspendBlocker=|mHoldingDisplaySuspendBlocker=' | head -n 5 || true
echo '=== settings get (read-only) ==='
for k in accelerometer_rotation user_rotation peak_refresh_rate min_refresh_rate; do
  printf '%s=%s\n' "$k" "$(settings get system "$k" 2>/dev/null || echo NA)"
done
REMOTE

# ---------- 7. 传感器与服务/设备节点 ----------
collect "35-sensors-services.txt" 40 "5 传感器状态、采样率上限、最近事件、服务与设备节点（只读）" <<'REMOTE'
echo '=== sensorservice summary ==='
dumpsys sensorservice 2>/dev/null | grep -E 'Total [0-9]+ h/w sensors|^0x[0-9a-f]+\)|maxRate=|Active sensors:' | head -n 60 || echo SENSORS_DUMP_FAIL
echo '=== sensorservice last lsm6dso events (trimmed) ==='
dumpsys sensorservice 2>/dev/null | awk '/^lsm6dso: last/{f=1} f && /ts=/{if(!first){first=$0} last=$0; n++} f && /^Active sensors:/{exit} END{print "event_samples=" n; if(first!="") print "first=" first; if(last!="") print "last=" last}' || true
echo '=== init services (read-only) ==='
for s in vendor.hexagonrpcd-sdsp vendor.sensors-hal-nabu vendor.camera.provider vendor.usb-hal-1-3 vendor.qseecomd keymaster-4-1 gatekeeper-1-0 keystore2 audioserver surfaceflinger system_server; do
  st="$(getprop init.svc.$s 2>/dev/null | tr -d '\r')"
  pid="$(getprop init.svc_debug_pid.$s 2>/dev/null | tr -d '\r')"
  if [ -z "$st" ]; then
    p2="$(pidof "$s" 2>/dev/null | awk '{print $1}')"
    if [ -n "$p2" ]; then st=running; pid="$p2"; else st=MISSING; fi
  fi
  printf '%s=%s pid=%s\n' "$s" "${st:-NA}" "${pid:-NA}"
done
echo '=== device nodes ==='
for n in /dev/fastrpc-sdsp /dev/fastrpc-cdsp /dev/fastrpc-adsp /dev/msm_npu /dev/video0; do
  if [ -e "$n" ]; then printf '%s=present\n' "$n"; else printf '%s=absent\n' "$n"; fi
done
printf 'v4l_subdev_count=%s\n' "$(ls /dev/v4l-subdev* 2>/dev/null | wc -l)"
for r in /sys/class/remoteproc/remoteproc*; do
  [ -d "$r" ] || continue
  printf '%s=%s\n' "$(basename "$r")" "$(cat "$r/state" 2>/dev/null || echo NA)"
done
echo '=== camera user space ==='
printf 'ro.hardware.camera=%s\n' "$(getprop ro.hardware.camera 2>/dev/null | tr -d '\r')"
dumpsys media.camera 2>/dev/null | grep -E 'Number of camera devices|Number of normal camera devices|Device [0-9] is' | head -n 15 || true
echo '=== suspend_stats path probe ==='
if [ -d /sys/power/suspend_stats ]; then
  echo 'suspend_stats_path=/sys/power/suspend_stats'
elif [ -r /sys/kernel/debug/suspend_stats ]; then
  echo 'suspend_stats_path=/sys/kernel/debug/suspend_stats'
else
  echo 'suspend_stats_path=MISSING'
fi
REMOTE

# ---------- 8. 休眠统计（机器可读，供 analyze-suspend-delta.sh 使用） ----------
collect "suspend_stats.txt" 25 "suspend_stats 键值对（只读，自动探测 sysfs/debugfs 路径）" <<'REMOTE'
if [ -d /sys/power/suspend_stats ]; then
  printf 'path=/sys/power/suspend_stats\n'
  for f in /sys/power/suspend_stats/*; do
    [ -f "$f" ] || continue
    printf '%s=%s\n' "$(basename "$f")" "$(cat "$f" 2>/dev/null)"
  done
elif [ -r /sys/kernel/debug/suspend_stats ]; then
  printf 'path=/sys/kernel/debug/suspend_stats\n'
  cat /sys/kernel/debug/suspend_stats 2>/dev/null
else
  printf 'path=MISSING\n'
fi
REMOTE

# ---------- 9. 服务表（机器可读，供 analyze 使用） ----------
collect "services.txt" 25 "关键服务 init 状态与 PID（只读）" <<'REMOTE'
for s in system_server surfaceflinger audioserver cameraserver mediaserver wificond qseecomd keystore2 vendor.hexagonrpcd-sdsp vendor.sensors-hal-nabu vendor.camera.provider vendor.qseecomd keymaster-4-1 gatekeeper-1-0 vendor.usb-hal-1-3 nabu-rtc-sync; do
  st="$(getprop init.svc.$s 2>/dev/null | tr -d '\r')"
  pid="$(getprop init.svc_debug_pid.$s 2>/dev/null | tr -d '\r')"
  if [ -z "$st" ]; then
    p2="$(pidof "$s" 2>/dev/null | awk '{print $1}')"
    if [ -n "$p2" ]; then st=running; pid="$p2"; else st=MISSING; fi
  fi
  printf '%s=%s pid=%s\n' "$s" "${st:-NA}" "${pid:-NA}"
done
REMOTE

# ---------- 10. 设备节点标记（机器可读，供 analyze 使用） ----------
collect "devices.txt" 20 "关键设备节点与节点标记（只读）" <<'REMOTE'
for pair in fastrpc_sdsp:/dev/fastrpc-sdsp fastrpc_cdsp:/dev/fastrpc-cdsp fastrpc_adsp:/dev/fastrpc-adsp msm_npu:/dev/msm_npu; do
  k="${pair%%:*}"; n="${pair#*:}"
  if [ -e "$n" ]; then printf '%s=present\n' "$k"; else printf '%s=absent\n' "$k"; fi
done
printf 'v4l_subdev_count=%s\n' "$(ls /dev/v4l-subdev* 2>/dev/null | wc -l)"
printf 'remoteproc0_state=%s\n' "$(cat /sys/class/remoteproc/remoteproc0/state 2>/dev/null || echo NA)"
printf 'ro_hardware_camera=%s\n' "$(getprop ro.hardware.camera 2>/dev/null | tr -d '\r')"
REMOTE

# ---------- 11. 热/频率/稳定性 ----------
collect "40-thermal-stability.txt" 40 "thermalservice、全部热区/cooling、cpufreq、内存/负载、tombstone/ANR（只读）" <<'REMOTE'
echo '=== thermal zones ==='
for z in /sys/class/thermal/thermal_zone*; do
  [ -r "$z/type" ] || continue
  printf '%s %s=%s\n' "$(basename "$z")" "$(cat "$z/type" 2>/dev/null)" "$(cat "$z/temp" 2>/dev/null)"
done
echo '=== BCL trip points ==='
for z in /sys/class/thermal/thermal_zone*; do
  t="$(cat "$z/type" 2>/dev/null || true)"
  case "$t" in
    pm8150b-bcl-lvl*)
      printf '%s type=%s temp=%s trip0=%s trip0_type=%s cdev0=%s\n' "$(basename "$z")" "$t" "$(cat "$z/temp" 2>/dev/null || echo NA)" "$(cat "$z/trip_point_0_temp" 2>/dev/null || echo NA)" "$(cat "$z/trip_point_0_type" 2>/dev/null || echo NA)" "$(cat "$z/cdev0" 2>/dev/null || echo NA)"
      ;;
  esac
done
echo '=== cooling devices ==='
for c in /sys/class/thermal/cooling_device*; do
  [ -r "$c/type" ] || continue
  printf '%s %s cur=%s max=%s\n' "$(basename "$c")" "$(cat "$c/type" 2>/dev/null)" "$(cat "$c/cur_state" 2>/dev/null)" "$(cat "$c/max_state" 2>/dev/null)"
done
echo '=== cpufreq ==='
for c in /sys/devices/system/cpu/cpu[0-9]*; do
  [ -d "$c/cpufreq" ] || continue
  printf '%s cur=%s max=%s hwmax=%s gov=%s\n' "$(basename "$c")" "$(cat "$c/cpufreq/scaling_cur_freq" 2>/dev/null || echo NA)" "$(cat "$c/cpufreq/scaling_max_freq" 2>/dev/null || echo NA)" "$(cat "$c/cpufreq/cpuinfo_max_freq" 2>/dev/null || echo NA)" "$(cat "$c/cpufreq/scaling_governor" 2>/dev/null || echo NA)"
done
echo '=== load/meminfo ==='
cat /proc/loadavg 2>/dev/null || true
grep -E 'MemTotal|MemFree|MemAvailable|Buffers|Cached|SwapTotal|SwapFree' /proc/meminfo 2>/dev/null || true
echo '=== thermalservice summary ==='
dumpsys thermalservice 2>/dev/null | grep -E 'Thermal Status|HAL Ready|IsStatusOverride|mValue=' | head -n 35 || echo THERMALSERVICE_DUMP_FAIL
echo '=== tombstones/anr (su read-only ls) ==='
printf 'tombstones_count=%s\n' "$(su -c 'ls /data/tombstones 2>/dev/null | wc -l' 2>/dev/null || echo NA)"
printf 'anr_count=%s\n' "$(su -c 'ls /data/anr 2>/dev/null | wc -l' 2>/dev/null || echo NA)"
su -c 'ls -1t /data/tombstones 2>/dev/null | head -n 5' 2>/dev/null || true
echo '=== activity ANR/crash related (filtered) ==='
dumpsys activity 2>/dev/null | grep -E 'ANR|Crash|Fatal|ProcessRecord.*not responding' | head -n 15 || true
REMOTE

# ---------- 12. RTC/时间 ----------
collect "45-rtc.txt" 25 "系统时间、RTC since_epoch、只读 hwclock、时区与 nabu-rtc-sync（只读）" <<'REMOTE'
printf 'epoch=%s\n' "$(date +%s)"
printf 'date_utc=%s\n' "$(date -u +%Y-%m-%dT%H:%M:%SZ)"
printf 'date_local=%s\n' "$(date '+%Y-%m-%d %H:%M:%S %Z')"
printf 'timezone=%s\n' "$(getprop persist.sys.timezone 2>/dev/null | tr -d '\r')"
printf 'rtc_since_epoch=%s\n' "$(cat /sys/class/rtc/rtc0/since_epoch 2>/dev/null || echo NA)"
printf 'rtc_sync_state=%s\n' "$(getprop init.svc.nabu-rtc-sync 2>/dev/null | tr -d '\r')"
printf 'rtc_sync_pid=%s\n' "$(getprop init.svc_debug_pid.nabu-rtc-sync 2>/dev/null | tr -d '\r')"
printf 'rtc_read_utc=%s\n' "$(toybox hwclock -r 2>&1 | head -n 1 || echo NA)"
REMOTE

# ---------- 13. 哈希/bind 挂载基线 ----------
collect "50-hashes.txt" 40 "关键库哈希/inode 与 bind 挂载状态（su 只读 stat/sha256sum）" <<'REMOTE'
su -c 'for p in /vendor/lib64/libcdsprpc.so /vendor/lib64/libcdsprpc_nabu.so /vendor/lib64/libwifi-hal.so /vendor/lib64/libv4l2_codec2_common_nabu.so /vendor/lib64/libv4l2_codec2_components_nabu.so /vendor/lib64/libv4l2_codec2_v4l2_nabu.so /vendor/lib64/libv4l2_codec2_common.so /vendor/lib64/libv4l2_codec2_components.so /vendor/lib64/libv4l2_codec2_v4l2.so /vendor/lib64/libcamx_gralloc_shim.so; do if [ -e "$p" ]; then printf "%s inode=%s size=%s sha256=%s\n" "$p" "$(stat -c "%i" "$p" 2>/dev/null)" "$(stat -c "%s" "$p" 2>/dev/null)" "$(sha256sum "$p" 2>/dev/null | cut -d" " -f1)"; else printf "MISSING %s\n" "$p"; fi; done' 2>&1 || echo SU_HASH_FAIL
echo '=== /proc/mounts key entries ==='
grep -E 'libcdsprpc|libv4l2_codec2|libcamx_gralloc_shim' /proc/mounts 2>/dev/null | head -n 30 || true
REMOTE

# ---------- 14. dmesg 原文 ----------
collect "dmesg.log" 30 "内核 dmesg 原始输出（只读，不清缓冲）" <<'REMOTE'
dmesg 2>/dev/null || echo DMESG_FAIL
REMOTE

# ---------- 15. 综合事实（供 summary 与场景判定，单次只读） ----------
collect "90-facts.txt" 45 "汇总事实键值（只读聚合，供 summary 生成）" <<'REMOTE'
kv() {
  v=$(printf '%s' "$2" | tr '\r\n' '  ' | sed 's/  */ /g; s/^ //; s/ $//')
  printf '%s=%s\n' "$1" "$v"
}
kv ts_utc "$(date -u +%Y-%m-%dT%H:%M:%SZ)"
kv ts_cst "$(date '+%Y-%m-%d %H:%M:%S %Z')"
kv boot_id "$(cat /proc/sys/kernel/random/boot_id 2>/dev/null || echo NA)"
kv kernel_release "$(uname -r 2>/dev/null || echo NA)"
kv slot "$(getprop ro.boot.slot_suffix 2>/dev/null | tr -d '\r')"
kv boot_completed "$(getprop sys.boot_completed 2>/dev/null | tr -d '\r')"
kv selinux "$(getenforce 2>/dev/null || echo NA)"
kv timezone "$(getprop persist.sys.timezone 2>/dev/null | tr -d '\r')"
kv hardware_camera "$(getprop ro.hardware.camera 2>/dev/null | tr -d '\r')"

kv battery_status "$(cat /sys/class/power_supply/battery/status 2>/dev/null || echo NA)"
kv battery_capacity "$(cat /sys/class/power_supply/battery/capacity 2>/dev/null || echo NA)"
kv battery_charge_counter "$(cat /sys/class/power_supply/battery/charge_counter 2>/dev/null || echo NA)"
kv battery_health "$(cat /sys/class/power_supply/battery/health 2>/dev/null || echo NA)"
kv battery_temp "$(cat /sys/class/power_supply/battery/temp 2>/dev/null || echo NA)"
kv battery_voltage_now "$(cat /sys/class/power_supply/battery/voltage_now 2>/dev/null || echo NA)"
kv battery_current_now "$(cat /sys/class/power_supply/battery/current_now 2>/dev/null || echo NA)"
kv usb_online "$(cat /sys/class/power_supply/pm8150b-charger/online 2>/dev/null || echo NA)"
kv usb_pm_status "$(cat /sys/class/power_supply/pm8150b-charger/status 2>/dev/null || echo NA)"
kv usb_pm_type "$(cat /sys/class/power_supply/pm8150b-charger/usb_type 2>/dev/null || echo NA)"
kv usb_pm_current_max "$(cat /sys/class/power_supply/pm8150b-charger/current_max 2>/dev/null || echo NA)"
kv ln8000_status "$(cat /sys/class/power_supply/ln8000-charger/status 2>/dev/null || echo NA)"
kv ln8000_input_current_limit "$(cat /sys/class/power_supply/ln8000-charger/input_current_limit 2>/dev/null || echo NA)"
kv ln8000_const_charge_voltage "$(cat /sys/class/power_supply/ln8000-charger/constant_charge_voltage 2>/dev/null || echo NA)"
kv tcpm_online "$(cat /sys/class/power_supply/tcpm-source-psy-c440000.spmi:pmic@2:typec@1500/online 2>/dev/null || echo NA)"
kv tcpm_voltage_now "$(cat /sys/class/power_supply/tcpm-source-psy-c440000.spmi:pmic@2:typec@1500/voltage_now 2>/dev/null || echo NA)"
kv typec_data_role "$(cat /sys/class/typec/port0/data_role 2>/dev/null || echo NA)"
kv typec_power_role "$(cat /sys/class/typec/port0/power_role 2>/dev/null || echo NA)"
kv typec_accessory_mode "$(cat /sys/class/typec/port0-partner/accessory_mode 2>/dev/null || echo NA)"
kv wakefulness "$(dumpsys power 2>/dev/null | grep -m1 'mWakefulness=')"

kv usb_ids=""
for d in /sys/bus/usb/devices/*; do
  [ -f "$d/idVendor" ] || continue
  usb_ids="$usb_ids$(cat "$d/idVendor" 2>/dev/null):$(cat "$d/idProduct" 2>/dev/null) "
done
kv usb_device_ids "$usb_ids"
dac=no
for d in /sys/bus/usb/devices/*; do
  [ -f "$d/idVendor" ] || continue
  if [ "$(cat "$d/idVendor" 2>/dev/null)" = "0bda" ] && [ "$(cat "$d/idProduct" 2>/dev/null)" = "4baf" ]; then dac=yes; fi
done
kv usb_dac_0bda_4baf "$dac"
kv asound_card_count "$(grep -cE '^ *[0-9]+ \[' /proc/asound/cards 2>/dev/null || echo 0)"
kv asound_cards "$(cat /proc/asound/cards 2>/dev/null || echo NA)"
kv snd_usb_audio_driver "$([ -d /sys/bus/usb/drivers/snd-usb-audio ] && echo present || echo absent)"
kv i2c_fsa4480 "$([ -e /sys/bus/i2c/devices/1-0043/name ] && cat /sys/bus/i2c/devices/1-0043/name 2>/dev/null || echo absent)"
kv i2c_cs35l41_count "$(for d in /sys/bus/i2c/devices/*; do [ -f "$d/name" ] && [ "$(cat "$d/name" 2>/dev/null)" = "cs35l41" ] && echo x; done | wc -l)"
kv sd_removable_count "$(for b in /sys/block/sd*; do [ -d "$b" ] || continue; [ "$(cat "$b/removable" 2>/dev/null)" = "1" ] && echo x; done | wc -l)"
kv removable_mount_lines "$(grep -cE ' /mnt/media_rw/| /mnt/usb| /storage/[0-9A-Fa-f]+-[0-9A-Fa-f]+' /proc/mounts 2>/dev/null || true)"
kv input_names "$(cat /proc/bus/input/devices 2>/dev/null | grep '^N:' | tr '\n' ';')"
kv input_handlers "$(cat /proc/bus/input/devices 2>/dev/null | grep '^H:' | tr '\n' ';')"
kv hid_devices "$(ls /sys/bus/hid/devices 2>/dev/null | tr '\n' ',')"
kv hidraw_nodes "$(ls /dev/hidraw* 2>/dev/null | tr '\n' ',')"
kv xiaomi_keyboard_enabled "$(su -c 'cat /sys/devices/platform/xiaomi_keyboard/xiaomi_keyboard_enabled' 2>/dev/null || echo NA)"
kv keyboard_hid_3206 "$(ls /sys/bus/hid/devices 2>/dev/null | grep -ci '3206' || true)"
kv mikb_irq "$(grep -iE 'MiKB' /proc/interrupts 2>/dev/null | tr '\n' ' ')"
kv hall_irq "$(grep -iE 'Hall Effect' /proc/interrupts 2>/dev/null | tr '\n' ' ')"
kv touchpanel_double_tap "$(cat /sys/touchpanel/double_tap 2>/dev/null || echo NA)"
kv touchpanel_pen "$(cat /sys/touchpanel/pen 2>/dev/null || echo NA)"
kv touchpanel_pen_gen2_force "$(cat /sys/touchpanel/pen_gen2_force 2>/dev/null || echo NA)"

kv bt_state "$(dumpsys bluetooth_manager 2>/dev/null | grep -m1 'State:' || true)"
kv bt_connection_state "$(dumpsys bluetooth_manager 2>/dev/null | grep -m1 'ConnectionState:' || true)"
kv bt_bonded_count "$(dumpsys bluetooth_manager 2>/dev/null | grep -m1 'Bonded devices:' | sed -n 's/.*Bonded devices: *\([0-9]*\).*/\1/p')"
kv bt_lily_present "$(dumpsys bluetooth_manager 2>/dev/null | grep -c 'LILY PODS' || true)"
kv bt_a2dp_active "$(dumpsys bluetooth_manager 2>/dev/null | grep -m1 'active_a2dp_devices:' || true)"
kv bt_a2dp_connected_count "$(dumpsys bluetooth_manager 2>/dev/null | grep -m1 'Connected count:' || true)"
kv bt_a2dp_source_state "$(dumpsys bluetooth_manager 2>/dev/null | grep -m1 'A2DP Source State:' || true)"
kv prop_a2dp_offload_supported "$(getprop ro.bluetooth.a2dp_offload.supported 2>/dev/null | tr -d '\r')"
kv prop_a2dp_offload_feature "$(getprop vendor.audio.feature.a2dp_offload.enable 2>/dev/null | tr -d '\r')"
kv audio_policy_hw_modules "$(dumpsys media.audio_policy 2>/dev/null | grep -m1 'Hardware modules' || true)"
bl_has="$(dumpsys media.audio_policy 2>/dev/null | awk '/Handle: [0-9]+; "/{inbl=($0 ~ /"bluetooth"/)} inbl && /"a2dp output"/{print "yes"; exit}')"
pr_has="$(dumpsys media.audio_policy 2>/dev/null | awk '/Handle: [0-9]+; "/{inpr=($0 ~ /"primary"/)} inpr && /"a2dp output"/{print "yes"; exit}')"
kv audio_policy_bluetooth_a2dp "${bl_has:-no}"
kv audio_policy_primary_a2dp "${pr_has:-no}"
kv audio_policy_usb_module "$(dumpsys media.audio_policy 2>/dev/null | grep -c 'Handle: [0-9]*; "usb"' || true)"
kv audio_connected "$(dumpsys audio 2>/dev/null | grep -A4 -E '^    Connected devices:|^    APM Connected device:' | tr '\n' ' ' | cut -c1-240)"

kv wifi_state "$(dumpsys wifi 2>/dev/null | grep -m1 'Wi-Fi is' || true)"
kv wifi_ssid "$(dumpsys wifi 2>/dev/null | grep -m1 -o 'mWifiInfo SSID: [^,]*' || true)"
kv wifi_rssi "$(dumpsys wifi 2>/dev/null | grep -m1 -o 'RSSI: [-0-9]*' || true)"
kv wifi_freq "$(dumpsys wifi 2>/dev/null | grep -m1 -o 'Frequency: [0-9]*MHz' || true)"
kv wifi_link "$(dumpsys wifi 2>/dev/null | grep -m1 -o 'Link speed: [^,]*' | head -n 1 || true)"
kv wifi_rx_link "$(dumpsys wifi 2>/dev/null | grep -m1 -o 'Rx Link speed: [^,]*' | head -n 1 || true)"
kv wifi_ip "$(ip addr show wlan0 2>/dev/null | grep -m1 'inet ' | awk '{print $2}')"
kv wifi_iw_link "$(iw dev wlan0 link 2>/dev/null | tr '\n' ' ' | cut -c1-240 || true)"

kv sf_active_mode "$(dumpsys SurfaceFlinger 2>/dev/null | grep -m1 'activeMode=')"
kv display_state "$(dumpsys display 2>/dev/null | grep -m1 'mState=')"
kv display_modes_info "$(dumpsys display 2>/dev/null | grep -m1 -o 'supportedModes \[.*\]' | cut -c1-260)"
kv display_modes_fps "$(dumpsys display 2>/dev/null | grep -o 'fps=[0-9.]*' | head -n 4 | tr '\n' ' ')"
kv accelerometer_rotation "$(settings get system accelerometer_rotation 2>/dev/null || echo NA)"
kv user_rotation "$(settings get system user_rotation 2>/dev/null || echo NA)"
kv peak_refresh_rate "$(settings get system peak_refresh_rate 2>/dev/null || echo NA)"
kv min_refresh_rate "$(settings get system min_refresh_rate 2>/dev/null || echo NA)"
kv drm_modes "$(for f in /sys/class/drm/card*-DSI-*/modes /sys/class/drm/card*-eDP-*/modes; do [ -r "$f" ] && tr '\n' ' ' < "$f"; done)"

kv sensors_total "$(dumpsys sensorservice 2>/dev/null | grep -m1 -E 'Total [0-9]+ h/w sensors' || true)"
kv sensors_max_rates "$(dumpsys sensorservice 2>/dev/null | grep -E 'maxRate=' | head -n 6 | tr '\n' ' ')"
kv sensor_last_first "$(dumpsys sensorservice 2>/dev/null | awk '/^lsm6dso: last/{f=1} f&&/ts=/{if(!first)first=$0} f&&/^Active sensors:/{exit} END{if(first!="")print first}')"
kv sensor_last_last "$(dumpsys sensorservice 2>/dev/null | awk '/^lsm6dso: last/{f=1} f&&/ts=/{last=$0} f&&/^Active sensors:/{exit} END{if(last!="")print last}')"
kv sensor_last_first_ts "$(dumpsys sensorservice 2>/dev/null | awk '/^lsm6dso: last/{f=1} f&&/ts=/{if(!first&&match($0,/ts=[0-9.]+/))first=substr($0,RSTART+3,RLENGTH-3)} f&&/^Active sensors:/{exit} END{if(first!="")print first}')"
kv sensor_last_last_ts "$(dumpsys sensorservice 2>/dev/null | awk '/^lsm6dso: last/{f=1} f&&/ts=/{if(match($0,/ts=[0-9.]+/))last=substr($0,RSTART+3,RLENGTH-3)} f&&/^Active sensors:/{exit} END{if(last!="")print last}')"
kv hexagonrpcd_state "$(getprop init.svc.vendor.hexagonrpcd-sdsp 2>/dev/null | tr -d '\r')"
kv hexagonrpcd_pid "$(getprop init.svc_debug_pid.vendor.hexagonrpcd-sdsp 2>/dev/null | tr -d '\r')"
kv sensors_hal_state "$(getprop init.svc.vendor.sensors-hal-nabu 2>/dev/null | tr -d '\r')"
kv sensors_hal_pid "$(getprop init.svc_debug_pid.vendor.sensors-hal-nabu 2>/dev/null | tr -d '\r')"
kv camera_provider_state "$(getprop init.svc.vendor.camera.provider 2>/dev/null | tr -d '\r')"
kv camera_provider_pid "$(getprop init.svc_debug_pid.vendor.camera.provider 2>/dev/null | tr -d '\r')"
if [ -d /sys/power/suspend_stats ]; then ssp=/sys/power/suspend_stats; elif [ -r /sys/kernel/debug/suspend_stats ]; then ssp=/sys/kernel/debug/suspend_stats; else ssp=MISSING; fi
kv suspend_stats_path "$ssp"
kv suspend_success "$(cat /sys/power/suspend_stats/success 2>/dev/null || echo NA)"
kv suspend_fail "$(cat /sys/power/suspend_stats/fail 2>/dev/null || echo NA)"
kv fastrpc_sdsp_node "$([ -e /dev/fastrpc-sdsp ] && echo present || echo absent)"
kv msm_npu_node "$([ -e /dev/msm_npu ] && echo present || echo absent)"
kv v4l_subdev_count "$(ls /dev/v4l-subdev* 2>/dev/null | wc -l)"
kv camera_devices "$(dumpsys media.camera 2>/dev/null | grep -E 'Number of camera devices' | head -n 1 || true)"

tmax=0; tname=none
for z in /sys/class/thermal/thermal_zone*; do
  [ -r "$z/type" ] || continue
  t="$(cat "$z/temp" 2>/dev/null || true)"
  case "$t" in ''|*[!0-9-]*) continue ;; esac
  if [ "$t" -gt "$tmax" ]; then tmax="$t"; tname="$(cat "$z/type" 2>/dev/null)"; fi
done
kv thermal_max_mc "$tmax"
kv thermal_max_zone "$tname"
bcl0=NA; bcl1=NA; bcl2=NA; bcl0t=NA; bcl1t=NA; bcl2t=NA
for z in /sys/class/thermal/thermal_zone*; do
  [ -r "$z/type" ] || continue
  t="$(cat "$z/type" 2>/dev/null)"
  case "$t" in
    pm8150b-bcl-lvl0) bcl0="$(cat "$z/temp" 2>/dev/null || echo NA)"; bcl0t="$(cat "$z/trip_point_0_temp" 2>/dev/null || echo NA)" ;;
    pm8150b-bcl-lvl1) bcl1="$(cat "$z/temp" 2>/dev/null || echo NA)"; bcl1t="$(cat "$z/trip_point_0_temp" 2>/dev/null || echo NA)" ;;
    pm8150b-bcl-lvl2) bcl2="$(cat "$z/temp" 2>/dev/null || echo NA)"; bcl2t="$(cat "$z/trip_point_0_temp" 2>/dev/null || echo NA)" ;;
  esac
done
kv bcl_lvl0_temp "$bcl0"
kv bcl_lvl0_trip "$bcl0t"
kv bcl_lvl1_temp "$bcl1"
kv bcl_lvl1_trip "$bcl1t"
kv bcl_lvl2_temp "$bcl2"
kv bcl_lvl2_trip "$bcl2t"
kv thermal_status "$(dumpsys thermalservice 2>/dev/null | grep -m1 'Thermal Status' || true)"
kv loadavg "$(cat /proc/loadavg 2>/dev/null || echo NA)"
kv mem_available_kb "$(awk '/MemAvailable:/ {print $2}' /proc/meminfo 2>/dev/null || echo NA)"
kv cpu_cur_max "$(for c in /sys/devices/system/cpu/cpu0 /sys/devices/system/cpu/cpu4 /sys/devices/system/cpu/cpu7; do printf '%s:%s/%s ' "$(basename "$c")" "$(cat "$c/cpufreq/scaling_cur_freq" 2>/dev/null || echo NA)" "$(cat "$c/cpufreq/scaling_max_freq" 2>/dev/null || echo NA)"; done)"

kv epoch "$(date +%s)"
kv rtc_since_epoch "$(cat /sys/class/rtc/rtc0/since_epoch 2>/dev/null || echo NA)"
kv rtc_delta_sec "$(e=$(date +%s); r=$(cat /sys/class/rtc/rtc0/since_epoch 2>/dev/null || echo ''); case "$r" in ''|*[!0-9-]*) echo NA ;; *) echo $((e - r)) ;; esac)"
kv hwclock_r "$(toybox hwclock -r 2>&1 | head -n 1 || echo NA)"
kv rtc_sync_state "$(getprop init.svc.nabu-rtc-sync 2>/dev/null | tr -d '\r')"
kv rtc_sync_pid "$(getprop init.svc_debug_pid.nabu-rtc-sync 2>/dev/null | tr -d '\r')"

kv tombstones_count "$(su -c 'ls /data/tombstones 2>/dev/null | wc -l' 2>/dev/null || echo NA)"
kv anr_count "$(su -c 'ls /data/anr 2>/dev/null | wc -l' 2>/dev/null || echo NA)"
kv logcat_lines "$(logcat -d 2>/dev/null | wc -l)"
kv logcat_crash_lines "$(logcat -d -b crash 2>/dev/null | wc -l)"
logcat -d 2>/dev/null | awk '
/FATAL EXCEPTION|ANR in |Watchdog.*killing/{fatal++}
/acquire_supported_features Error:-3|logger Error -3/{wifi_err3++}
/Nl80211Native/{nl++}
/APM failed to make available device/{apm++}
{ line=tolower($0); if (line ~ /multiple cursor planes|encountered multiple cursor/) drm++ }
/hci0.*(Frame reassembly failed|command timeout|HCI_ERROR)/{bt++}
/NabuSensors|NabuSsc/{nabu++}
END{
  printf "logcat_fatal=%d\n", fatal+0
  printf "logcat_wifi_err3=%d\n", wifi_err3+0
  printf "logcat_nl80211=%d\n", nl+0
  printf "logcat_apm_error=%d\n", apm+0
  printf "logcat_drmhwc_cursor=%d\n", drm+0
  printf "logcat_bt_hci_err=%d\n", bt+0
  printf "logcat_nabu_sensors=%d\n", nabu+0
}'
dmesg 2>/dev/null | awk '
/Oops|BUG:|Kernel panic|Call trace/{fatal++}
/Assign memory protection call failed -22/{scm++}
/Transfer while suspended/{tr++}
/wakealarm fd failed|wakealarm.*fd.*fail/{wk++}
END{
  printf "dmesg_lines=%d\n", NR
  printf "dmesg_scm_minus22=%d\n", scm+0
  printf "dmesg_transfer_suspended=%d\n", tr+0
  printf "dmesg_wakealarm_fd=%d\n", wk+0
  printf "dmesg_fatal=%d\n", fatal+0
}'
REMOTE

# ---------- 16. 本机工具/归档脚本与设备侧已有测试二进制 ----------
local_section_begin "60-tools.txt" "本机归档脚本路径与设备已有测试二进制（只读 ls）"
{
  printf '=== 本机归档脚本/辅助工具（只读路径检测）===\n'
  for p in \
    "$ARCHIVE_S7/S96-npu-b9/b9-soak.sh" \
    "$ARCHIVE_S7/S96-sensors-rot/b10-slpi-rediscovery-test.sh" \
    "/tmp/s102_camera2_capture" \
    "$ARCHIVE_S7/S102-final/raw/verify-v6-coldboot-aperture.log"; do
    if [ -e "$p" ]; then
      printf 'PRESENT %s\n' "$p"
    else
      printf 'MISSING %s\n' "$p"
    fi
  done
} >> "$OUT_DIR/60-tools.txt"

collect "61-device-tools.txt" 25 "设备侧 /vendor/bin 与 /data/local/tmp 已有测试文件（只读 ls）" <<'REMOTE'
echo '=== /vendor/bin relevant ==='
for p in "/vendor/bin/ssc_probe" "/vendor/bin/nabu-tee" "/vendor/bin/nabu-rtc-set" "/vendor/bin/rtcwake" "/vendor/bin/sensors.qti"; do
  if [ -e "$p" ]; then ls -l "$p" 2>/dev/null; else echo "MISSING $p"; fi
done
echo '=== /data/local/tmp relevant ==='
ls -la /data/local/tmp 2>/dev/null | grep -iE 's102|camera|b9|b10|soak|slpi|nabu|ssc|\.sh$' | head -n 40 || true
echo '=== host-provided external scripts on device ==='
for p in /data/local/tmp/b9-soak.sh /data/local/tmp/b10-slpi-rediscovery-test.sh /data/local/tmp/s102_camera2_capture /data/local/tmp/b9_soak.sh; do
  if [ -e "$p" ]; then echo "PRESENT $p"; else echo "MISSING $p"; fi
done
echo '=== Aperture package ==='
pm list packages 2>/dev/null | grep -E 'org.lineageos.aperture' || echo APERTURE_MISSING
REMOTE

# ---------- 17. 本地生成 summary 与场景检查段 ----------
fact() {
  local key="$1"
  local v
  v="$(grep -m1 "^${key}=" "$OUT_DIR/90-facts.txt" 2>/dev/null | cut -d= -f2-)" || true
  printf '%s' "${v:-NA}"
}

fact_has() {
  local key="$1" needle="$2"
  case "$(fact "$key")" in
    *"$needle"*) return 0 ;;
    *) return 1 ;;
  esac
}

SUMMARY="$OUT_DIR/summary.txt"
SCEN_DIR="$OUT_DIR/scenarios"
mkdir -p "$SCEN_DIR"

scenario_ready_text() {
  case "$1" in
    B1)
      if [ "$(fact accelerometer_rotation)" = "1" ] && fact_has sensors_total "5 h/w sensors, 5 running" && [ "$(fact hexagonrpcd_state)" = "running" ] && [ "$(fact fastrpc_sdsp_node)" = "present" ]; then
        printf '前置就绪（需人工物理四方向旋转 + 休眠唤醒后恢复确认）'
      else
        printf '未就绪（检查 accelerometer_rotation/5 传感器/SLPI/fastrpc-sdsp）'
      fi
      ;;
    B3)
      if [ "$(fact keyboard_hid_3206)" != "0" ] && [ -n "$(fact hid_devices)" ]; then
        printf '键盘盖已枚举（需人工实键/触控板/合盖断电/开盖唤醒）'
      else
        printf '缺配件/开关未启用（当前 xiaomi_keyboard_enabled=%s, 3206 HID=%s；需实体键盘盖并在 Nabu Extensions 启用键盘）' "$(fact xiaomi_keyboard_enabled)" "$(fact keyboard_hid_3206)"
      fi
      ;;
    B4)
      if [ "$(fact usb_dac_0bda_4baf)" = "yes" ]; then
        printf '数字小尾巴已在线（可做 UAC 播放/录音路由与策略观测）'
      else
        printf '缺数字 USB-C 小尾巴 0bda:4baf（当前 USB=%s；模拟耳机 accessory_mode=%s，A4 模拟链路另有代码缺口）' "$(fact usb_device_ids)" "$(fact typec_accessory_mode)"
      fi
      ;;
    B5)
      if [ "$(fact prop_a2dp_offload_supported)" = "false" ] && [ "$(fact prop_a2dp_offload_feature)" = "false" ] && [ "$(fact audio_policy_bluetooth_a2dp)" = "yes" ] && [ "$(fact audio_policy_primary_a2dp)" = "no" ]; then
        if [ "$(fact bt_lily_present)" != "0" ] && [ "$(fact bt_a2dp_connected_count)" = "Connected count: 0" ]; then
          printf '策略就绪；LILY PODS 已配对但当前离线（需用户打开耳机盒/连接后观测自动切换）'
        elif fact_has bt_a2dp_active "[]"; then
          printf '策略就绪；当前无 A2DP 活动设备（需连接耳机后观测）'
        else
          printf '策略就绪且存在活动/路由证据（需听感确认）'
        fi
      else
        printf '策略前置异常（检查 a2dp_offload 属性/bluetooth 与 primary 模块 A2DP 端口）'
      fi
      ;;
    B6)
      if [ "$(fact sd_removable_count)" = "0" ]; then
        printf 'Wi-Fi STA 基线在线；缺 OTG 鼠标/U 盘（可移动块设备=%s，USB=%s）；热点/P2P/BT 共存需独占受控窗口' "$(fact sd_removable_count)" "$(fact usb_device_ids)"
      else
        printf '检测到可移动/OTG 设备线索，需人工确认后进入独占窗口'
      fi
      ;;
    B7)
      if [ "$(fact usb_online)" = "1" ] || [ "$(fact tcpm_online)" = "1" ]; then
        printf '充电基线在线（%s/%s，battery %s/%s%%）；真实协议/温升/BCL trip 需真实充电器与独占窗口，禁止人为过流/低温/触发注入' "$(fact usb_pm_type)" "$(fact usb_pm_current_max)" "$(fact battery_status)" "$(fact battery_capacity)"
      else
        printf '当前未检测到 USB 充电在线；需接入真实充电器后复测'
      fi
      ;;
    B8)
      if [ "$(fact fastrpc_sdsp_node)" = "present" ] && [ "$(fact hexagonrpcd_state)" = "running" ] && [ "$(fact suspend_stats_path)" != "MISSING" ]; then
        printf '前置就绪（suspend_stats success=%s fail=%s）；需用户手动休眠/唤醒或父代理受控休眠循环' "$(fact suspend_success)" "$(fact suspend_fail)"
      else
        printf '未就绪（检查 fastrpc-sdsp/hexagonrpcd/suspend_stats）'
      fi
      ;;
    B9)
      printf '只读基线就绪（thermal_max=%s mC@%s, load=%s, tombstones=%s, anr=%s）；长时负载/重启 soak 需独立独占窗口与用户确认' "$(fact thermal_max_mc)" "$(fact thermal_max_zone)" "$(fact loadavg)" "$(fact tombstones_count)" "$(fact anr_count)"
      ;;
    B10)
      if fact_has sensors_total "5 h/w sensors, 5 running" && [ "$(fact hexagonrpcd_state)" = "running" ] && [ "$(fact sensors_hal_state)" = "running" ]; then
        printf '传感器/SLPI 前置就绪（需独立受控窗口执行重发现实测；本工具不触发 SLPI 重启）'
      else
        printf '未就绪（5 传感器/SLPI/HAL 状态需复核）'
      fi
      ;;
    B11)
      if [ "$(fact rtc_sync_state)" = "running" ]; then
        printf 'RTC 同步就绪（delta=%ss, nabu-rtc-sync running）；跨天关机保持需用户长窗口配合' "$(fact rtc_delta_sec)"
      else
        printf 'RTC 同步服务异常（nabu-rtc-sync=%s）' "$(fact rtc_sync_state)"
      fi
      ;;
    *) printf '未选择' ;;
  esac
}

scenario_detail() {
  local id="$1"
  local f="$SCEN_DIR/scenario-${id}.txt"
  {
    printf '# S110 场景 %s 只读检查\n' "$id"
    printf 'collected_utc=%s\n' "$(date -u +%Y-%m-%dT%H:%M:%SZ)"
    printf 'serial=%s\n' "$SERIAL"
    printf 'out_dir=%s\n' "$OUT_DIR"
    printf 'readiness=%s\n' "$(scenario_ready_text "$id")"
    case "$id" in
      B1)
        printf 'accelerometer_rotation=%s\nuser_rotation=%s\n' "$(fact accelerometer_rotation)" "$(fact user_rotation)"
        printf 'sensors=%s\nsensor_max_rates=%s\n' "$(fact sensors_total)" "$(fact sensors_max_rates)"
        printf 'sensor_last_ts=%s -> %s\n' "$(fact sensor_last_first_ts)" "$(fact sensor_last_last_ts)"
        printf 'hexagonrpcd=%s pid=%s fastrpc_sdsp=%s\n' "$(fact hexagonrpcd_state)" "$(fact hexagonrpcd_pid)" "$(fact fastrpc_sdsp_node)"
        printf 'manual_step=物理旋转平板四方向（桌面方向0/1/2/3）并记录 user_rotation/朝向；随后手动休眠唤醒复测传感器事件推进。\n'
        ;;
      B3)
        printf 'xiaomi_keyboard_enabled=%s\nhid_devices=%s\nhidraw=%s\nkeyboard_hid_3206=%s\n' "$(fact xiaomi_keyboard_enabled)" "$(fact hid_devices)" "$(fact hidraw_nodes)" "$(fact keyboard_hid_3206)"
        printf 'input_names=%s\ninput_handlers=%s\nmikb_irq=%s\nhall_irq=%s\n' "$(fact input_names)" "$(fact input_handlers)" "$(fact mikb_irq)" "$(fact hall_irq)"
        printf 'manual_step=连接实体键盘盖并在系统 UI 启用键盘开关；确认 HID 3206:3ffc/输入设备出现，再测按键、触控板、合盖断电与开盖唤醒；不要与其他 pinctrl 项同轮混测。\n'
        ;;
      B4)
        printf 'usb_device_ids=%s\nusb_dac_0bda_4baf=%s\nasound_card_count=%s\nasound_cards=%s\n' "$(fact usb_device_ids)" "$(fact usb_dac_0bda_4baf)" "$(fact asound_card_count)" "$(fact asound_cards)"
        printf 'snd_usb_audio_driver=%s\nusb_policy_module=%s\n' "$(fact snd_usb_audio_driver)" "$(fact audio_policy_usb_module)"
        printf 'typec_accessory_mode=%s\ni2c_fsa4480=%s\ni2c_cs35l41_count=%s\n' "$(fact typec_accessory_mode)" "$(fact i2c_fsa4480)" "$(fact i2c_cs35l41_count)"
        printf 'audio_connected=%s\nlogcat_apm_error=%s\n' "$(fact audio_connected)" "$(fact logcat_apm_error)"
        printf 'manual_step=数字小尾巴（0bda:4baf）与 USB-C 模拟耳机分开测；插入后核对 /proc/asound/cards、AudioPolicy usb 路由与 APM 日志；模拟耳机需无源转接头且 A4 链路尚未补齐。\n'
        ;;
      B5)
        printf 'bt_state=%s\nbt_connection=%s\nbt_bonded_count=%s\nbt_lily_present=%s\n' "$(fact bt_state)" "$(fact bt_connection_state)" "$(fact bt_bonded_count)" "$(fact bt_lily_present)"
        printf 'bt_a2dp_active=%s\nbt_a2dp_connected=%s\nbt_a2dp_source=%s\n' "$(fact bt_a2dp_active)" "$(fact bt_a2dp_connected_count)" "$(fact bt_a2dp_source_state)"
        printf 'prop_a2dp_offload_supported=%s\nprop_a2dp_offload_feature=%s\n' "$(fact prop_a2dp_offload_supported)" "$(fact prop_a2dp_offload_feature)"
        printf 'audio_policy_hw_modules=%s\naudio_policy_bluetooth_a2dp=%s\nprimary_a2dp=%s\n' "$(fact audio_policy_hw_modules)" "$(fact audio_policy_bluetooth_a2dp)" "$(fact audio_policy_primary_a2dp)"
        printf 'manual_step=用户打开耳机盒/连接后播放音乐，观察 Active A2DP 与策略路由切换，并人工听感确认。\n'
        ;;
      B6)
        printf 'wifi_state=%s\nwifi_ssid=%s\nwifi_rssi=%s\nwifi_freq=%s\nwifi_link=%s\nwifi_rx_link=%s\nwifi_ip=%s\n' "$(fact wifi_state)" "$(fact wifi_ssid)" "$(fact wifi_rssi)" "$(fact wifi_freq)" "$(fact wifi_link)" "$(fact wifi_rx_link)" "$(fact wifi_ip)"
        printf 'wifi_iw_link=%s\n' "$(fact wifi_iw_link)"
        printf 'sd_removable_count=%s\nremovable_mount_lines=%s\nusb_device_ids=%s\n' "$(fact sd_removable_count)" "$(fact removable_mount_lines)" "$(fact usb_device_ids)"
        printf 'manual_step=热点/P2P/BT 共存与 OTG 鼠标/U 盘需独立窗口；会改变网络/连接状态，先记录当前 SSID/IP 便于恢复。\n'
        ;;
      B7)
        printf 'battery_status=%s capacity=%s charge_counter=%s health=%s temp=%s voltage_now=%s current_now=%s\n' "$(fact battery_status)" "$(fact battery_capacity)" "$(fact battery_charge_counter)" "$(fact battery_health)" "$(fact battery_temp)" "$(fact battery_voltage_now)" "$(fact battery_current_now)"
        printf 'usb_online=%s usb_pm_status=%s usb_pm_type=%s usb_pm_current_max=%s\n' "$(fact usb_online)" "$(fact usb_pm_status)" "$(fact usb_pm_type)" "$(fact usb_pm_current_max)"
        printf 'ln8000_status=%s input_current_limit=%s const_charge_voltage=%s tcpm_online=%s tcpm_voltage_now=%s\n' "$(fact ln8000_status)" "$(fact ln8000_input_current_limit)" "$(fact ln8000_const_charge_voltage)" "$(fact tcpm_online)" "$(fact tcpm_voltage_now)"
        printf 'bcl_lvl0_temp=%s trip=%s lvl1_temp=%s trip=%s lvl2_temp=%s trip=%s thermal_max=%s@%s\n' "$(fact bcl_lvl0_temp)" "$(fact bcl_lvl0_trip)" "$(fact bcl_lvl1_temp)" "$(fact bcl_lvl1_trip)" "$(fact bcl_lvl2_temp)" "$(fact bcl_lvl2_trip)" "$(fact thermal_max_mc)" "$(fact thermal_max_zone)"
        printf 'manual_step=仅真实插拔/真实充电器/真实温度观察；不注入模拟温度、不人为制造过流或低电量。\n'
        ;;
      B8)
        printf 'suspend_stats_path=%s success=%s fail=%s\n' "$(fact suspend_stats_path)" "$(fact suspend_success)" "$(fact suspend_fail)"
        printf 'hexagonrpcd=%s pid=%s fastrpc_sdsp=%s wakefulness=%s\n' "$(fact hexagonrpcd_state)" "$(fact hexagonrpcd_pid)" "$(fact fastrpc_sdsp_node)" "$(fact wakefulness)"
        printf 'dmesg_transfer_suspended=%s dmesg_wakealarm_fd=%s dmesg_scm_minus22=%s\n' "$(fact dmesg_transfer_suspended)" "$(fact dmesg_wakealarm_fd)" "$(fact dmesg_scm_minus22)"
        printf 'manual_step=用两次 preflight 或 observe-window 生成 before/after 快照，用户手动电源键休眠/唤醒；随后运行 analyze-suspend-delta.sh before_dir after_dir。\n'
        ;;
      B9)
        printf 'thermal_max=%s@%s thermal_status=%s\n' "$(fact thermal_max_mc)" "$(fact thermal_max_zone)" "$(fact thermal_status)"
        printf 'loadavg=%s mem_available_kb=%s cpu_cur_max=%s\n' "$(fact loadavg)" "$(fact mem_available_kb)" "$(fact cpu_cur_max)"
        printf 'tombstones=%s anr=%s logcat_fatal=%s dmesg_fatal=%s logcat_crash_lines=%s\n' "$(fact tombstones_count)" "$(fact anr_count)" "$(fact logcat_fatal)" "$(fact dmesg_fatal)" "$(fact logcat_crash_lines)"
        printf 'manual_step=长时 load/重启 soak 须在独立窗口、用户确认后由父代理使用 b9-soak.sh；本脚本只做只读基线。\n'
        ;;
      B10)
        printf 'sensors_total=%s\nsensor_max_rates=%s\nsensor_last_ts=%s -> %s\n' "$(fact sensors_total)" "$(fact sensors_max_rates)" "$(fact sensor_last_first_ts)" "$(fact sensor_last_last_ts)"
        printf 'hexagonrpcd=%s pid=%s sensors_hal=%s pid=%s\n' "$(fact hexagonrpcd_state)" "$(fact hexagonrpcd_pid)" "$(fact sensors_hal_state)" "$(fact sensors_hal_pid)"
        printf 'scm_minus22=%s logcat_nabu_sensors=%s\n' "$(fact dmesg_scm_minus22)" "$(fact logcat_nabu_sensors)"
        printf 'manual_step=重发现实测（hexagonrpcd/slpi-restart 触发）必须由父代理在单独受控窗口执行；本工具不触发重启；休眠恢复与长期功耗另行观察。\n'
        ;;
      B11)
        printf 'epoch=%s rtc_since_epoch=%s rtc_delta_sec=%s\n' "$(fact epoch)" "$(fact rtc_since_epoch)" "$(fact rtc_delta_sec)"
        printf 'hwclock_read=%s timezone=%s rtc_sync_state=%s pid=%s\n' "$(fact hwclock_r)" "$(fact timezone)" "$(fact rtc_sync_state)" "$(fact rtc_sync_pid)"
        printf 'manual_step=记录当前 epoch/RTC；长窗口关机隔夜后重新只读核对日期/时间/时区，并与联网时间对照。\n'
        ;;
    esac
  } > "$f"
}

{
  printf '# S110 B 组场景只读前置盘点摘要\n'
  printf 'serial=%s\n' "$SERIAL"
  printf 'out_dir=%s\n' "$OUT_DIR"
  printf 'collected_utc=%s\n' "$(fact ts_utc)"
  printf 'collected_cst=%s\n' "$(fact ts_cst)"
  printf 'kernel=%s\n' "$(fact kernel_release)"
  printf 'slot=%s boot_completed=%s selinux=%s hardware_camera=%s\n' "$(fact slot)" "$(fact boot_completed)" "$(fact selinux)" "$(fact hardware_camera)"
  printf '\n## 核心基线\n'
  printf 'boot_id=%s\n' "$(fact boot_id)"
  printf 'battery: status=%s capacity=%s%% charge_counter=%s health=%s temp=%s current_now=%s voltage_now=%s\n' "$(fact battery_status)" "$(fact battery_capacity)" "$(fact battery_charge_counter)" "$(fact battery_health)" "$(fact battery_temp)" "$(fact battery_current_now)" "$(fact battery_voltage_now)"
  printf 'charger: usb_online=%s pm_status=%s usb_type=%s current_max=%s ln8000=%s input_limit=%s tcpm_online=%s tcpm_v=%s\n' "$(fact usb_online)" "$(fact usb_pm_status)" "$(fact usb_pm_type)" "$(fact usb_pm_current_max)" "$(fact ln8000_status)" "$(fact ln8000_input_current_limit)" "$(fact tcpm_online)" "$(fact tcpm_voltage_now)"
  printf 'usb: ids=%s dac_0bda_4baf=%s typec_data=%s typec_power=%s accessory_mode=%s\n' "$(fact usb_device_ids)" "$(fact usb_dac_0bda_4baf)" "$(fact typec_data_role)" "$(fact typec_power_role)" "$(fact typec_accessory_mode)"
  printf 'audio: cards=%s snd_usb_audio=%s fsa4480=%s cs35l41=%s policy_modules=%s usb_module=%s\n' "$(fact asound_cards)" "$(fact snd_usb_audio_driver)" "$(fact i2c_fsa4480)" "$(fact i2c_cs35l41_count)" "$(fact audio_policy_hw_modules)" "$(fact audio_policy_usb_module)"
  printf 'bluetooth: state=%s connection=%s bonded=%s LILY_present=%s active_a2dp=%s a2dp_connected=%s offload=%s/%s policy(bt_a2dp=%s primary_a2dp=%s)\n' "$(fact bt_state)" "$(fact bt_connection_state)" "$(fact bt_bonded_count)" "$(fact bt_lily_present)" "$(fact bt_a2dp_active)" "$(fact bt_a2dp_connected_count)" "$(fact prop_a2dp_offload_supported)" "$(fact prop_a2dp_offload_feature)" "$(fact audio_policy_bluetooth_a2dp)" "$(fact audio_policy_primary_a2dp)"
  printf 'wifi: state=%s ssid=%s rssi=%s freq=%s link=%s rx_link=%s ip=%s\n' "$(fact wifi_state)" "$(fact wifi_ssid)" "$(fact wifi_rssi)" "$(fact wifi_freq)" "$(fact wifi_link)" "$(fact wifi_rx_link)" "$(fact wifi_ip)"
  printf 'display: active=%s state=%s modes_fps=%s rotation_accel=%s user_rotation=%s peak=%s min=%s drm_modes=%s\n' "$(fact sf_active_mode)" "$(fact display_state)" "$(fact display_modes_fps)" "$(fact accelerometer_rotation)" "$(fact user_rotation)" "$(fact peak_refresh_rate)" "$(fact min_refresh_rate)" "$(fact drm_modes)"
  printf 'keyboard: enabled_sysfs=%s hid=%s hidraw=%s hid_3206=%s handlers=%s mikb_irq=%s hall_irq=%s\n' "$(fact xiaomi_keyboard_enabled)" "$(fact hid_devices)" "$(fact hidraw_nodes)" "$(fact keyboard_hid_3206)" "$(fact input_handlers)" "$(fact mikb_irq)" "$(fact hall_irq)"
  printf 'touchpanel: double_tap=%s pen=%s pen_gen2_force=%s\n' "$(fact touchpanel_double_tap)" "$(fact touchpanel_pen)" "$(fact touchpanel_pen_gen2_force)"
  printf 'sensors: %s maxRates=%s last_ts=%s->%s hexagonrpcd=%s/%s sensors_hal=%s/%s fastrpc_sdsp=%s\n' "$(fact sensors_total)" "$(fact sensors_max_rates)" "$(fact sensor_last_first_ts)" "$(fact sensor_last_last_ts)" "$(fact hexagonrpcd_state)" "$(fact hexagonrpcd_pid)" "$(fact sensors_hal_state)" "$(fact sensors_hal_pid)" "$(fact fastrpc_sdsp_node)"
  printf 'suspend: path=%s success=%s fail=%s wakefulness=%s\n' "$(fact suspend_stats_path)" "$(fact suspend_success)" "$(fact suspend_fail)" "$(fact wakefulness)"
  printf 'thermal: max=%s@%s status=%s bcl(lvl0=%s/trip%s, lvl1=%s/trip%s, lvl2=%s/trip%s) load=%s mem_avail_kb=%s cpu=%s\n' "$(fact thermal_max_mc)" "$(fact thermal_max_zone)" "$(fact thermal_status)" "$(fact bcl_lvl0_temp)" "$(fact bcl_lvl0_trip)" "$(fact bcl_lvl1_temp)" "$(fact bcl_lvl1_trip)" "$(fact bcl_lvl2_temp)" "$(fact bcl_lvl2_trip)" "$(fact loadavg)" "$(fact mem_available_kb)" "$(fact cpu_cur_max)"
  printf 'stability: tombstones=%s anr=%s logcat_fatal=%s dmesg_fatal=%s logcat_crash_lines=%s\n' "$(fact tombstones_count)" "$(fact anr_count)" "$(fact logcat_fatal)" "$(fact dmesg_fatal)" "$(fact logcat_crash_lines)"
  printf 'logcat: wifi_err3=%s nl80211=%s apm_error=%s drmhwc_cursor=%s bt_hci_err=%s nabu_sensors=%s\n' "$(fact logcat_wifi_err3)" "$(fact logcat_nl80211)" "$(fact logcat_apm_error)" "$(fact logcat_drmhwc_cursor)" "$(fact logcat_bt_hci_err)" "$(fact logcat_nabu_sensors)"
  printf 'dmesg: scm_minus22=%s transfer_suspended=%s wakealarm_fd=%s lines=%s\n' "$(fact dmesg_scm_minus22)" "$(fact dmesg_transfer_suspended)" "$(fact dmesg_wakealarm_fd)" "$(fact dmesg_lines)"
  printf 'rtc: delta_sec=%s hwclock=%s timezone=%s sync=%s/%s\n' "$(fact rtc_delta_sec)" "$(fact hwclock_r)" "$(fact timezone)" "$(fact rtc_sync_state)" "$(fact rtc_sync_pid)"
  printf 'camera: %s provider=%s/%s v4l_subdev_count=%s msm_npu=%s\n' "$(fact camera_devices)" "$(fact camera_provider_state)" "$(fact camera_provider_pid)" "$(fact v4l_subdev_count)" "$(fact msm_npu_node)"
  printf '\n## A 项前置条件\n'
  printf -- '- A12 电池满电: status=%s capacity=%s%% charge_counter=%s health=%s temp=%s; %s\n' "$(fact battery_status)" "$(fact battery_capacity)" "$(fact battery_charge_counter)" "$(fact battery_health)" "$(fact battery_temp)" "$([ "$(fact battery_status)" = "Full" ] && printf '已出现 status=Full；拔线后 100→99→… 仍需用户拔电观察' || printf '尚未见 Full；需持续观察满充/拔电曲线')"
  printf -- '- A13 刷新率: active=%s; 支持模式 fps=%s（S107 口径：dumpsys display/DRM 仅 120/60 两档，无 90Hz 档）；60/120 物理触控与笔手感需人工确认\n' "$(fact sf_active_mode)" "$(fact display_modes_fps)"
  printf -- '- A14 双击唤醒: touchpanel double_tap=%s pen=%s; 物理双击需先在系统界面/Nabu Extensions 启用后人工灭屏双击（脚本不写 sysfs）\n' "$(fact touchpanel_double_tap)" "$(fact touchpanel_pen)"
  printf -- '- A4/B4 模拟耳机: accessory_mode=%s, typec data_role=%s; FSA4480=%s; 需无源 USB-C 模拟转接头与全链路补齐，不能以数字 DAC 结果代替\n' "$(fact typec_accessory_mode)" "$(fact typec_data_role)" "$(fact i2c_fsa4480)"
  printf '\n## B 项前置就绪表（%s）\n' "$(printf '%s' "$SELECTED" | sed 's/^ //; s/ $//')"
  printf '%-5s | %-8s | %s\n' "项" "状态" "当前前置/所需配件或窗口"
  for s in "${ALL_SCENARIOS[@]}"; do
    if is_selected "$s"; then
      status="未就绪"
      case "$(scenario_ready_text "$s")" in
        前置就绪*|策略就绪*|充电基线*|只读基线*|传感器/SLPI*|RTC*|键盘盖已*|数字小尾巴*) status="就绪/需人工" ;;
      esac
      printf '%-5s | %-8s | %s\n' "$s" "$status" "$(scenario_ready_text "$s")"
    fi
  done
  printf '\n## 建议立即执行的只读使用方式\n'
  printf -- '- 本输出目录 %s 保留原始输出与 commands.tsv（含每段 UTC 时间、命令、rc）。\n' "$OUT_DIR"
  printf -- '- 场景详情文件位于 %s/scenario-*.txt。\n' "$SCEN_DIR"
  printf -- '- 人工操作期间另开终端运行 observe-window.sh <标签> <秒数> 采集被动前后对比；B8 可用预检前后目录交给 analyze-suspend-delta.sh。\n'
  if [ "${#MISSING[@]}" -gt 0 ]; then
    printf '\n## MISSING/失败项\n'
    for m in "${MISSING[@]}"; do printf -- '- %s\n' "$m"; done
  else
    printf '\n## MISSING/失败项\n- 无（所有采集段 rc=0；空值/NA 请见各原始段）\n'
  fi
} > "$SUMMARY"

for s in "${ALL_SCENARIOS[@]}"; do
  if is_selected "$s"; then
    scenario_detail "$s"
  fi
done

# ---------- 18. 收尾记录 ----------
record_row "summary.txt" "$(date -u +%Y-%m-%dT%H:%M:%SZ)" "local" "0" "OK" "生成中文摘要与场景就绪判定" "local summary generation"

printf 'OK: 只读前置盘点完成\n'
printf 'OUT_DIR=%s\n' "$OUT_DIR"
printf 'SUMMARY=%s\n' "$SUMMARY"
printf 'SELECTED=%s\n' "$(printf '%s' "$SELECTED" | sed 's/^ //; s/ $//')"
if [ "${#MISSING[@]}" -gt 0 ]; then
  printf 'MISSING=%s\n' "${MISSING[*]}"
fi
exit 0
