# S110 只读前置盘点（2026-12-26 20:45 CST）

- 采集命令：`preflight-readonly.sh --out-dir /home/qtx/s110-work/b-runbook/scenario-results/final-20261226`（原始输出含 `commands.tsv`，20 段全部 `rc=0`、`MISSING=0`）。
- 设备：`2d3c290a`，槽 `_a`，`sys.boot_completed=1`；本次全程未重启、未刷写、未发送输入事件、未写设置/属性/sysfs/日志清缓冲（仅只读采集 + 只读 `su -c`）。
- 系统：Linux `7.3.2-4k-g219da3263dac #14 SMP PREEMPT Sat Dec 26 15:55:03 CST 2026 aarch64`；SELinux 运行时 `Permissive`；`ro.hardware.camera=qcom`；时区 `Asia/Shanghai`；`boot_id=bb34f164-1520-40b0-aa31-d23a3f7b5ce3`。
- 原始文件（大日志输入保留本机，不入库）：`/home/qtx/s110-work/b-runbook/scenario-results/final-20261226/`（`05-system.txt`、`10-power.txt`、`15-usb-audio.txt`、`20-bluetooth.txt`、`25-wifi.txt`、`30-display.txt`、`35-sensors-services.txt`、`40-thermal-stability.txt`、`45-rtc.txt`、`50-hashes.txt`、`60-tools.txt`、`61-device-tools.txt`、`90-facts.txt`、`dmesg.log`、`commands.tsv`、`summary.txt`、`scenarios/`、`commands/*.sh`）。

## 1. 电源 / 充电基线（含 A12）

| 字段 | 当前值 | 来源 |
|---|---|---|
| battery status / capacity | **`Full` / `100%`** | `10-power.txt`、`90-facts.txt` |
| battery charge_counter | **`8720000`**（=设计容量 8,720,000） | 同上 |
| battery health / temp | `Cool` / `130`（13.0°C） | 同上；S107 较暖时曾为 `Good`，当前环境偏冷，记录温度对照，不判损坏 |
| battery voltage_now / current_now | `4,398,670 µV` / `4,882 µA`（采集瞬间，Full 下小幅波动） | `90-facts.txt` |
| `dumpsys battery` | `USB powered: true`、`AC powered: false`、`level: 100`、`status: 5`、`Charge counter: 8720000`、`Max charging current: 5859`、`Max charging voltage: 4398670`、`temperature: 130`、`health: 2` | `10-power.txt` |
| USB 供电在线 | `pm8150b-charger online=1`、`status=Full`、`usb_type=Unknown [SDP] DCP CDP`、`current_max=1300000 µA`（1.3 A） | `90-facts.txt`、`10-power.txt` |
| 充电泵/限流 | `ln8000-charger status=Charging`、`input_current_limit=3050000 µA`、`constant_charge_voltage=4470000 µV` | 同上 |
| `tcpm` | `online=1`、`voltage_now=5000000 µV`（5V）、`current_now=0`、`usb_type=... PD PD_PPS ...` | 同上 |
| Type-C 角色 | `port0/data_role=host [device]`（当前 `[device]`），`power_role=source [sink]`（当前 `[sink]`），`usb_role=.../role=device`；`accessory_mode=none` | `10-power.txt`、`90-facts.txt` |

**A12 结论**：本次已直接观测到 **`status=Full` + `capacity=100` + `charge_counter=8720000`**（此前 S107 报告为 `Charging/100`）。剩余待用户验证的是**拔电后 `100→99→…` 单调下降曲线**；注意拔掉充电线会断开 USB ADB（见 RUNBOOK 0/2 节）。当前 `health=Cool` 对应 13°C 低温分类，非故障；后续温度回升可复核。

## 2. USB / 音频外设基线（含 B4/A4）

| 字段 | 当前值 | 来源 |
|---|---|---|
| USB 设备列表 | 仅 root hub：`usb1 1d6b:0002 xHCI Host Controller`、`usb2 1d6b:0003 xHCI Host Controller` | `15-usb-audio.txt` |
| 数字 USB-C 小尾巴 `0bda:4baf` | **未接入**（`usb_dac_0bda_4baf=no`） | `90-facts.txt` |
| `/proc/asound/cards` | 仅 `0 [X5]: sm8150 - Xiaomi Pad 5`（`asound_card_count=1`） | 同上 |
| `snd-usb-audio` 驱动 | 已注册（`/sys/bus/usb/drivers/snd-usb-audio` present），无 USB 声卡 | 同上 |
| I2C 音频器件 | `1-0043 fsa4480`、`2-0040..0043` 4×`cs35l41`、`1-0051 ln8000`、`0-0011 ktz8866`、`3-003b p9418` | `15-usb-audio.txt` |
| Type-C 配件模式 | `port0-partner/accessory_mode=none`、`type=not_dfp`、`supports_usb_power_delivery=no` | 同上 |
| AudioPolicy 模块 | `Hardware modules (4)`：Handle 10 `primary`、18 `usb`、26 `r_submix`、34 `bluetooth` | 同上 |
| `usb` 模块端口 | `usb_accessory output`、`usb_device output`（`USB Device Out`/`USB Headset Out`）、`usb_device input`（`USB Device In`/`USB Headset In`） | 同上 |
| 当前外部音频连接 | `Connected devices:` / `APM Connected device:` 均为空（无外部音频设备路由） | 同上 |
| 输入设备 | `gpio-keys`(event3, handler `xiaomi-kb-lid`)、`pm8941_pwrkey`(event4)、`pm8941_resin`(event5)、`Xiaomi Pad 5 Headset Jack`(event0)、触摸(event1)、笔(event2) | `15-usb-audio.txt`、`90-facts.txt` |
| 数字小尾巴前置 | 无 USB 0bda:4baf，`/proc/asound` 无 card1 | B4 缺配件 |
| 模拟耳机前置 | `accessory_mode=none`，无模拟/数字耳机在线；A4 模拟链路仍有代码缺口 | A4 未就绪 |

**B4 结论**：数字 USB-C 小尾巴需用户接 ASUS USB2.0 Audio（`0bda:4baf`）后复测 UAC/AudioPolicy 路由；模拟 USB-C 耳机需无源转接头且 A4 全链路补齐后另验，数字 DAC 结果不能代替 A4。四扬声器/长时/蓝牙耳机听感需人工窗口。

## 3. 蓝牙基线（含 B5）

| 字段 | 当前值 | 来源 |
|---|---|---|
| 蓝牙开关/状态 | `State: ON` | `20-bluetooth.txt` |
| 已配对设备 | `Bonded devices: 1`：`LILY PODS`（BR/EDR Dual，地址掩码 `XX:XX:XX:XX:8A:C4`） | 同上（原始含地址，本文掩码） |
| 连接状态 | **`ConnectionState: STATE_DISCONNECTED`** | 同上 |
| A2DP 活动设备 | `active_a2dp_devices: []`；`Connected count: 0` | 同上 |
| A2DP 角色 | `A2DP Source State: Enabled`、`A2DP Sink State: Disabled` | 同上 |
| Offload 属性 | `ro.bluetooth.a2dp_offload.supported=false`、`vendor.audio.feature.a2dp_offload.enable=false`；`A2dpOffloadEnabled: false`、`mA2dpOffloadEnabled: false` | 同上 |
| AudioPolicy 路由 | `bluetooth`（Handle 34）含 `"a2dp output"` + `BT A2DP Out/Headphones/Speaker`；`primary` 无 A2DP（`audio_policy_bluetooth_a2dp=yes`、`primary_a2dp=no`） | `90-facts.txt`、`15-usb-audio.txt` |

**B5 结论**：A2DP offload 关闭属性与 bluetooth 模块 A2DP 路由已就绪（S107 修复保持）；`LILY PODS` 已配对但当前离线，需用户打开耳机盒/连接后实测自动输出切换与听感。

## 4. 键盘盖 / OTG / 可移动存储基线（含 B3/B6）

| 字段 | 当前值 | 来源 |
|---|---|---|
| `xiaomi_keyboard_enabled` | **`0`**（su 只读 `cat`） | `90-facts.txt` |
| HID 设备 | `/sys/bus/hid/devices` 为空（`hid_devices=`）；无 `/dev/hidraw*`；`keyboard_hid_3206=0` | 同上、`15-usb-audio.txt` |
| 输入 handler | `gpio-keys` handler 为 `event3 xiaomi-kb-lid`；无键盘/触控板/鼠标 event 节点 | `15-usb-audio.txt` |
| MiKB 中断 | 无 `MiKB` 行；`Hall Effect Sensor` IRQ 141 计数 `0` | 同上 |
| USB OTG 设备 | 无（仅 root hub；无鼠标/键盘/U盘/串口） | 同上 |
| 可移动块设备 | `/sys/block/sd*` 为内置 KIOXIA UFS LUN，`sd_removable_count=0` | `90-facts.txt` |
| 可移动介质挂载 | `removable_mount_lines=0`（无 `/mnt/media_rw`/`/mnt/usb` 或 U 盘挂载） | 同上 |
| `/sys/class/switch` | 不存在 | `15-usb-audio.txt` |
| 触控/笔节点 | `/sys/touchpanel/{double_tap=0,fod_status=0,game_mode=0,pen=1,pen_gen2_force=0}` | `90-facts.txt`、`15-usb-audio.txt` |

**B3 结论**：当前无实体键盘盖枚举且键盘开关为 0；需用户接实体键盘盖并在 Nabu Extensions 启用后再验键位/触控板/合盖断电/开盖唤醒。**不与其他 pinctrl 项同轮混测**。  
**B6 结论**：Wi‑Fi STA 基线在线；当前无 OTG 鼠标/U 盘，需配件并在独占窗口验鼠标输入与 U 盘读写（工具只读枚举，不挂载/不读写 U 盘）。热点/P2P/BT 共存会改变网络状态，需单独窗口。

## 5. 显示 / 旋转 / 传感器 / SLPI / 相机基线（含 A13/A14/B1/B10/A1）

| 字段 | 当前值 | 来源 |
|---|---|---|
| SurfaceFlinger activeMode | `id=0, hwcId=2, 1600x2560, vsyncRate=120.00 Hz` | `30-display.txt`、`90-facts.txt` |
| Display supportedModes | mode 1 `fps/vsync=119.99995`；mode 2 `fps/vsync=59.999973`；无 90Hz 档 | `30-display.txt` |
| DRM modes | `/sys/class/drm/card1-DSI-1/modes` 两行 `1600x2560`（`drm_modes=1600x2560 1600x2560`） | `90-facts.txt` |
| 屏幕/电源状态 | `dumpsys display mState=OFF`；`mWakefulness=Dozing`（盘点时用户屏幕熄灭/Doze） | `30-display.txt`、`90-facts.txt` |
| 旋转/刷新率设置 | `accelerometer_rotation=1`、`user_rotation=1`、`peak_refresh_rate=null`、`min_refresh_rate=null` | 同上 |
| 硬件传感器 | **`Total 5 h/w sensors, 5 running 1 disabled clients`**：`lsm6dso` 加速度 200Hz、陀螺 200Hz；`ak0991x` 磁力 100Hz；`tcs3701` 光感 on-change；`Rotation Vector` 200Hz | `35-sensors-services.txt`、`90-facts.txt` |
| 最近传感器缓存 | `lsm6dso: last 50 events` ts `2856.964653493`（wall 19:39:28）→`2865.868259635`（wall 19:39:37）；屏幕 Dozing/无新订阅时缓存不刷新，不作为停更 | 同上 |
| 传感器/SLPI 服务 | `vendor.hexagonrpcd-sdsp=running pid=1485`；`vendor.sensors-hal-nabu=running pid=1166`；`/dev/fastrpc-sdsp=present` | `services.txt`、`90-facts.txt` |
| 设备节点 | `/dev/fastrpc-sdsp`、`/dev/fastrpc-cdsp`、`/dev/fastrpc-adsp`、`/dev/msm_npu`、`/dev/video0` present；`v4l_subdev_count=16`；remoteproc0–3 均 `running` | `90-facts.txt`、`35-sensors-services.txt` |
| 相机 | `ro.hardware.camera=qcom`；`vendor.camera.provider=running pid=1158`；`Number of camera devices: 4`（均 closed，无占用） | `35-sensors-services.txt`、`90-facts.txt` |
| A13 口径 | S107：`activeMode` 可在 60/120 切换，60Hz 截屏 1600×2560 非黑；无 90Hz 按**面板/模式定义事实**（dumpsys display/DRM 仅两档），不作缺失档位；物理触控/笔手感待人工 | S107 + 本次只读 |
| A14 口径 | 节点已上线且当前 `double_tap=0`、`pen=1`；物理双击前需用户在 UI 开启双击唤醒（当前关闭），工具不写 sysfs；S107 已验 1/0 写回读/日志/电源键冒烟，物理双击与笔/s2idle 待人工 | 本次只读 + S107 |
| A1 剩余 | 预览/拍照已由 S102-final v6 实机通过；录像/变焦/长稳待人工 Aperture 场景（本只读窗口未打开相机） | S102-final + 本次只读 |

## 6. 休眠 / 热 / 稳定性 / 网络基线（含 B7/B8/B9/B11）

| 字段 | 当前值 | 来源 |
|---|---|---|
| suspend_stats 路径 | `/sys/power/suspend_stats` present；`/sys/kernel/debug/suspend_stats` absent | `suspend_stats.txt`、`30-display` 探测 |
| suspend_stats 计数 | `success=0`、`fail=0`；`failed_freeze/prepare/resume/resume_early/resume_noirq/suspend/suspend_late/suspend_noirq` 全 0；`last_failed_*` 空 | `suspend_stats.txt` |
| 休眠相关 dmesg | `Assign memory protection call failed -22=0`、`Transfer while suspended=0`、`wakealarm fd failed=0`、`fatal=0`（`dmesg.log` 共 1046 行） | `90-facts.txt`、`dmesg.log` |
| 热区 | `40-thermal-stability.txt` 快照最高 `26100 mC @ cpu6-top-thermal`；`90-facts` 采集瞬间最高 `25300 mC @ cpu5-bottom-thermal`（温度波动）；battery zone `13000 mC`（13.0°C）；Thermal Status 0 | 同上 |
| BCL 热区 | `pm8150b-bcl-lvl0/1/2` temp=0、trip_point_0_temp=1、trip0_type=passive、cdev0=NA；当前无 BCL trip | `40-thermal-stability.txt` |
| Cooling 设备 | 6 个：cpufreq-cpu0/4/7、devfreq gpu、ath10k_thermal、npu；`cur_state` 全 0（max 分别 17/16/20/5/100/5） | 同上 |
| CPU/负载/内存 | `loadavg=0.70 0.58 0.37 1/1928 20688`；`MemAvailable=6921724 kB`；`cpu0 1036800/1785600`、`cpu4 1497600/2419200`、`cpu7 2841600/2841600`（governor schedutil） | `90-facts.txt` |
| tombstones / ANR | `/data/tombstones=100`（历史基线存量）；`/data/anr=0`；logcat crash buffer 0；logcat fatal/ANR/Watchdog 0 | `40-thermal-stability.txt`、`90-facts.txt` |
| 当前 logcat 基线 | 当前 main 缓冲 27,297 行；`bt_hci_err=2`（均为 18:51:56、18:52:10 开机 `Frame reassembly failed (-84)`）；`NabuSensors/NabuSsc=9`（启动发现/5 传感器暴露正常 W 级日志）；`wifi_err3=0`、`nl80211=0`、`apm_error=0`、`drmhwc_cursor=0`（仅当前保留缓冲；S109 历史 A22 刷屏仍在待修复清单） | `90-facts.txt` |
| Wi‑Fi STA | `Wi-Fi is enabled`；SSID `CMCC-9G6Q_5G`，BSSID `18:3c:b7:5f:1c:c0`，MAC 掩码 `ce:XX:XX:XX:XX:4d`，5GHz `5220MHz`，WPA2-PSK；RSSI `-61/-62 dBm`（iw -61）；`Rx 390Mbps`（Max 866）、`Rx VHT-MCS4 80MHz`；WifiInfo `Link speed -1Mbps`（驱动/省电上报）；IP `192.168.1.247/24`，网关 `192.168.1.1`；`iw link` 在线 | `25-wifi.txt`、`90-facts.txt` |
| RTC/时间 | `epoch=1798289115`、`rtc_since_epoch=1798289115`（**delta=0s**）；`toybox hwclock -r`=`2026-12-26 12:45:15+0000`；时区 `Asia/Shanghai`；`nabu-rtc-sync=running pid=1218` | `45-rtc.txt`、`90-facts.txt` |
| 关键服务 | `system_server 1442`、`surfaceflinger 1194`、`audioserver 1184`、`camera provider 1158`、`vendor.usb-hal-1-3 1167`、`vendor.qseecomd 875`、`keymaster-4-1 894`、`gatekeeper-1-0 895`、`keystore2 897`、`wificond 1304`、`hexagonrpcd 1485`、`sensors-hal 1166` 均 running | `services.txt`、`35-sensors-services.txt` |

## 7. 哈希 / bind-mount 基线（只读）

| 文件 | inode / 大小 | SHA-256 | 说明 |
|---|---|---|---|
| `/vendor/lib64/libcdsprpc.so` 与 `libcdsprpc_nabu.so` | 同 inode `19968371` / 457,928 B | `2de10c73a2952b3f75f2a56e802c7f0597e908c75859e610a6471ee7023b2482` | FastRPC bind-mount 生效（S107/S108） |
| `/vendor/lib64/libv4l2_codec2_common.so` 与 `_nabu.so` | 同 inode `19975059` / 616,368 B | `ea3a6b8e08cb9878c41bf58d48393e13d9f91080e8299c9ac934d8ec0c8d2550` | S108 Codec2 预构建 bind 覆盖 |
| `/vendor/lib64/libv4l2_codec2_components.so` 与 `_nabu.so` | 同 inode `19975079` / 259,992 B | `1e314b6cd82fecb3822cbf8b5db58e940e5198f0b4dc2961354a9ba9830a319b` | 同上 |
| `/vendor/lib64/libv4l2_codec2_v4l2.so` 与 `_nabu.so` | 同 inode `19975094` / 219,032 B | `43a4dca65a7a1be8f9750f579ea292a654d606dd9097092f3b6e39f58bcca282` | 同上 |
| `/vendor/lib64/libwifi-hal.so` | inode `19975204` / 663,488 B | `68c278f9a7f176f1b34687a9939ec2993709f663400596b0d6d92df6e757dded` | 与清单 A8 一致：仍不是 A8 曾验证的 `aee448dd…`，A8 未闭环 |
| `/vendor/lib64/libcamx_gralloc_shim.so` | inode `19966581` / 35,856 B | `c8292c4e47a251352342eedff311bb20446c3267c78247985aefebed0e58a6cd` | 相机用户态 shim 存在 |

`/proc/mounts` 仅显示 `/dev/block/dm-4` 对 `libcdsprpc.so` 与三个 `libv4l2_codec2_*.so` stock 路径的只读挂载（与各自 `_nabu.so` 同 inode）。

## 8. 工具与测试资产探测

- 本机（`60-tools.txt`）：`S96-npu-b9/b9-soak.sh` **PRESENT**；`S96-sensors-rot/b10-slpi-rediscovery-test.sh` **PRESENT**；`/tmp/s102_camera2_capture` **PRESENT**；`S102-final/raw/verify-v6-coldboot-aperture.log` PRESENT。
- 设备 `/vendor/bin`（`61-device-tools.txt`）：`ssc_probe`(57,296 B)、`nabu-tee`(14,496 B)、`nabu-rtc-set`(14,472 B)、`rtcwake` symlink、`sensors.qti`(59,976 B) 存在。
- 设备 `/data/local/tmp`：`s102_camera2_capture`(14,248 B)、`s102_camx_probe`、`s102_front_dual`、`s102_front_only`、`s102_rear_dual`、`s102_nnapi_test`、`camera_v3..v7.ko`、历史 wav 采集文件存在；**无** `b9-soak.sh`/`b10-slpi-rediscovery-test.sh`（两者仅本机归档，执行时须由主机调用/推送前确认范围）。
- Aperture：`package:org.lineageos.aperture` 已安装。

## 9. 就绪结论表（B 组与 A 组人工项）

| 项目 | 当前前置状态 | 缺配件 / 需人工或受控窗口 |
|---|---|---|
| **B1** | 前置就绪：`accelerometer_rotation=1`、5/5 传感器 running、maxRate 200Hz、hexagonrpcd/fastrpc-sdsp 正常；屏幕 Dozing 时缓存旧时间戳非故障 | 需用户物理四方向旋转 + 手动休眠/唤醒，确认旋转与事件推进 |
| **B3** | 未就绪：`xiaomi_keyboard_enabled=0`、无 HID 3206、无 hidraw、无 MiKB IRQ | 需实体键盘盖 + 用户在 Nabu Extensions 启用键盘；独占窗口（不混 pinctrl） |
| **B4** | 未就绪（外设）：无 0bda:4baf、无 card1、无模拟耳机；策略 `usb`/`bluetooth` 模块与 4×cs35l41/FSA4480 已在 | 缺 ASUS USB2.0 Audio 数字小尾巴；模拟耳机缺无源转接头且 A4 代码未补齐；四扬声器/长时需人工听感窗口 |
| **B5** | 策略就绪：offload=false/false，bluetooth 模块含 a2dp、primary 无；`LILY PODS` 已配对但 `STATE_DISCONNECTED`、`active_a2dp=[]` | 需用户打开耳机盒/连接 `LILY PODS` 并播放，观测自动切换 + 人工听感 |
| **B6** | Wi‑Fi STA 基线在线（`CMCC-9G6Q_5G` 5GHz/-61dBm/192.168.1.247）；无 OTG 外设/可移动介质 | 需 OTG 转接+USB 鼠标+U 盘；热点/P2P/BT 共存需单独窗口（会改网络，先记录基线） |
| **B7** | 充电基线在线：USB 5V/PD、`pm8150b online=1 current_max=1.3A`、`ln8000 Charging input_limit=3.05A`、battery Full/100%/8720000；BCL 三区 temp=0/trip=1 passive | 需真实充电器插拔/温升/自然 BCL trip 的独占窗口；**禁止**注入模拟温度/人为过流/低电量 |
| **B8** | 前置就绪：`/sys/power/suspend_stats` success=0/fail=0；`fastrpc-sdsp` present；hexagonrpcd running；dmesg `Transfer/wakealarm/-22=0`；当前 Dozing | 需用户手动电源键休眠/唤醒 1–3 次（或父代理受控循环），使用 `analyze-suspend-delta.sh`；独占窗口，不与 B10 SLPI 同轮 |
| **B9** | 只读基线就绪：thermal max 25–26°C；Thermal Status 0；load 0.70；tombstones=100（存量）、ANR=0、fatal=0；关键服务运行 | 长时 `load`/`reboot` soak 需最后独占窗口并由用户确认（现有 `b9-soak.sh`；本工具不执行压测/重启；不含充放电循环） |
| **B10** | 前置就绪：5/5 传感器 running、maxRate 200/100Hz、hexagonrpcd/传感器 HAL running、`fastrpc-sdsp` present、`-22=0`；`ssc_probe` 存在；重发现脚本仅本机归档 | 需父代理受控独占窗口执行 `b10-slpi-rediscovery-test.sh` 触发实测（本工具不触发）；休眠恢复/长期精度功耗另行验证；不与 B8 同轮 |
| **B11** | 同步就绪：epoch/RTC delta=0s、`hwclock -r` UTC 一致、时区 Asia/Shanghai、`nabu-rtc-sync` running | 跨天关机保持需用户手动关机隔夜/≥数小时并重新只读核对；Enforcing 回归待 A6（当前 Permissive，禁止 `setenforce`） |
| **A12** | `status=Full`、`capacity=100`、`charge_counter=8720000` 已出现；health=Cool/temp=13°C | 需用户拔电观察 `100→99→…` 单调下降（拔线会断 USB ADB）；单独窗口 |
| **A13** | 两档 119.99995/59.999973、active 120.00Hz；无 90Hz（S107 口径：面板/模式定义事实） | 需用户在设置切换 60/120 + 人工确认触控/笔手感；不写设置/sysfs |
| **A14** | 节点上线；`double_tap=0`、`pen=1`；当前关闭状态 | 需用户在 UI/Nabu Extensions 开启双击唤醒后，物理灭屏双击 + 笔/s2idle 人工确认；脚本不写 sysfs |
| **A4** | 未就绪：`accessory_mode=none`，无模拟耳机；FSA4480 驱动在但链路有代码缺口 | 需 A4 专项补齐代码 + 无源 USB-C 模拟转接头；不能用数字 DAC 结果替代 |
| **A1 剩余** | 相机基线就绪：ro.hardware.camera=qcom、4 devices、16 subdev、provider pid 1158、Aperture 已装；`s102_camera2_capture` 存在 | 录像/变焦/长稳需用户在 Aperture 手动物理操作 + `observe-window` 观测，本只读轮未打开相机 |

## 10. 本次只读采集的证明与限制

- `preflight-readonly.sh` 运行退出码 `0`；`commands.tsv` 20 行全部 `rc=0`/`OK`，无 `MISSING`；所有远端片段均通过 `adb -s 2d3c290a shell sh -s` 执行只读命令。
- 额外只做了一次 5 秒 `observe-window.sh smoke-readonly` 冒烟（输出在 `/home/qtx/s110-work/b-runbook/observe-smoke/`，只读快照 + `logcat -d -T`），以及纯本地 `analyze-suspend-delta.sh` 夹具测试（PASS/FAIL 两种 case 符合预期）；未执行任何设备写操作、输入注入、开关切换、相机/音频操作或休眠/重启/压测。
- 限制：部分 sysfs 属性值/温度/logcat 计数随时间与屏幕状态变化（例如温度 ±1°C、logcat 缓冲保留窗口）；正式验收前仍需按 RUNBOOK 重新跑窗口对应 `preflight` 与 `observe-window`，以该次输出为准。
