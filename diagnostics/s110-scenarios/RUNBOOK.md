# S110 场景验收中文运行手册（A 组剩余 + B 组）

- 适用设备：Xiaomi Pad 5（`nabu`），序列号 `2d3c290a`，测试槽 A，ACK 7.3.2 / crDroid Android 17（S108/S109 基线；内核 `7.3.2-4k-g219da3263dac #14`，SELinux 运行时 Permissive）。
- 编写日期：2026-12-26（CST）。证据级别：**静态 / 设备只读 / 内核级 / Android 运行时**；本手册中的脚本只产生只读与运行时观测证据，**不会代替人工听感、触感、物理动作和相机操作**。
- 当前实机盘点结果见同目录 [`baseline-inventory.md`](baseline-inventory.md)；本次实际只读原始输出在本机 `/home/qtx/s110-work/b-runbook/scenario-results/final-20261226/`（大文件不入库）。

## 0. 工具、输出与通用约定

```text
工具包目录：diagnostics/s110-scenarios/（远端 worktree /home/q3in/nabu-ack73/work-s110/wt-b-runbook）
前置盘点：  ./preflight-readonly.sh [--serial 2d3c290a] [--out-dir DIR] [--only B1,B8,B10]
被动观测：  ./observe-window.sh <标签> <秒数> [--interval 2] [--out-dir DIR] [--dry-run]
B8 解析：   ./analyze-suspend-delta.sh <before_dir> <after_dir>   （0=PASS, 1=FAIL, 2=输入错误）
默认输出根：/home/qtx/s110-work/scenario-results/<UTC 时间戳>/
```

- 先跑 `preflight-readonly.sh --only <项>` 记录测试前基线；人工操作期间另开终端跑 `observe-window.sh`；结束后再跑一次 `preflight-readonly.sh --only <项>` 留对照。每次输出目录内 `summary.txt` 给出就绪度与变化摘要，`commands.tsv` 记录每段 UTC 时间、完整命令与 rc。
- 观测窗口中的 `before/`、`after/` 与 `preflight-readonly.sh` 输出目录格式兼容，可直接交给 `analyze-suspend-delta.sh`（B8 专用）。
- 所有脚本只读，**不执行**：按键/触控/鼠标注入、属性或设置写入、`setenforce`、Wi‑Fi/蓝牙开关或配对、系统服务启停、驱动加载卸载、挂载/卸载、音频播放/录音、打开相机、日志清缓冲、sysfs 写入、强制 SLPI/hexagonrpcd 重启、休眠压测、长时负载或重启。
- `observe-window.sh` 的采样间隔默认 3 秒，单次采样在本机约耗时 1–3 秒；`--interval` 是最小等待间隔。若窗口期间 USB ADB 断开（例如拔线、切 OTG host），脚本会记录 `errors.log` 并继续计时；**请在窗口结束前把 USB 接回电脑**，结束时的 `logcat -d -T <start_ts>` 会从设备日志环形缓冲补抓整段增量（只要缓冲未滚动）。若需要全程在线观测，可提前由用户启用无线调试并用 `--serial <ip:port>`（本工具不代发网络配置命令）。
- 每次验收建议把关键摘要与选定原始日志归档到父代理报告目录（如 `reports/bringup/runtime/S7/S110-scenarios/raw/<窗口>-<项>/`）；大 `logcat`/`dmesg`/采样文件保留本机 `/home/qtx/s110-work/`，报告只引用关键数值和时间戳。

### 0.1 全局安全红线（违反则立即停止本窗口）

1. 不人为制造过流、低电量、过温；**禁止写入** `/sys/class/thermal/thermal_zone*/emul_temp`、BCL/charger/charging 相关 sysfs，不写任何 touchpanel/`double_tap`/`pen`/`game_mode` 节点（A14 当前节点 `double_tap=0`，启用必须由用户在系统 UI/Nabu Extensions 点选，不靠脚本代写）。
2. 不执行任何重启/关机/刷机/`fastboot`/擦除命令；本手册的关机、重启 soak、SLPI 重启均为人工或父代理在明确确认的独占窗口执行，不由本工具自动触发。
3. 不修改 `/mnt/vendor/persist`、`modemst`/`fsg`/GPT 等不可恢复分区；不触碰原厂 slot B/stock 4.14 基线。
4. 相机、音频、蓝牙、USB 写入/听感测试只能由用户通过系统 UI 或已确认的父代理受控窗口进行；不要占用用户屏幕或抢焦点。
5. B10 的 `slpi-restart`/`hexagonrpcd` 重发现触发与 B8 休眠**不得同轮交叉**；B3 键盘盖测试不与其他 pinctrl 项同轮混测；B9 长稳/重启 soak 必须最后单独窗口并先获用户确认。
6. 任何“通过”必须有实机量化证据；只读配置正确/日志无报错不能代替听感、触感与物理动作确认。历史已知未闭环项（如 A8 WiFi 告警、A22 drmhwc 多 cursor、A20 热点 offload 等）应如实记录并归入对应主项，不能伪造成场景通过。

### 0.2 已知正常/基线噪声排除表

以下内容在对应场景中作为**已知基线噪声或历史未闭环项**单独记录，不直接把场景判为失败；但必须确认没有伴随的**新增功能异常**（断连、掉声、重启、崩溃、tombstone、ANR、传感器停更等）：

| 日志/现象 | 归因/处理 |
|---|---|
| `Nl80211Native ... band 8/16` | 已知 WLAN/共存固件日志噪声；除非伴随断网/重连失败，否则不计 B6 失败。 |
| `update_engine prefs_->GetInt64(kPrefsPreviousSlot)` | 首次启动 prefs 缺失噪声（A21），非场景故障。 |
| `CHIUSECASE [ERROR] EnumerateCameras` | 实际为 INFO，4 个逻辑 camera 枚举成功；非相机失败。 |
| `ln8000_interrupt_handler` | IRQ 正常日志。 |
| `NativeTombstoneManager` 扫描历史 tombstone | 不是本轮新增崩溃；以 `/data/tombstones` 前后增量为准。 |
| `Bluetooth: hci0: Frame reassembly failed (-84)` | 开机初期历史 HCI 噪声（当前 logcat 缓冲 2 条，18:51:56/18:52:10），A21；仅当窗口内新增且伴随蓝牙故障时计入。 |
| `NabuSensors: ... starting SSC discovery / exposed SSC sensor` | 传感器 HAL 启动日志为 W 级正常输出（当前启动共 9 条）；非报错。 |
| `cs35l41 ... br-br/tr-tr/bl-bl/tl-tl` 缺失后回退 `br/tr/bl/tl` | 固件命名回退噪声（A19）；回退成功且听感正常不算 B4 失败。 |
| `ath10k pre-cal/cal/firmware-6.bin` 缺失、`ath10k_snoc invalid MAC choosing random` | 已知 A19 回退噪声；Wi‑Fi 关联/吞吐正常时不计 B6 失败，但记录当前 MAC。 |
| `drmhwc: Encountered multiple cursor planes...` | 已知未闭环 A22，不属于场景功能失败；记录本窗口新增计数；不得据此把 B 项判通过。 |
| `acquire_supported_features Error:-3` / `logger Error -3` | 已知 A8 未闭环（当前 `libwifi-hal.so` 仍为 `68c278f9…`，不是 A8 曾验证的 `aee448dd…`）；记录但不作为 B6 失败依据，单列回归证据。 |
| 开机音乐/音频策略 `invalid volume index`、`StreamHalAidl getRecommendedLatencyModes Failed`、Codec2 初始化 `-19`、PowerHAL `stored` 告警、相机 `cam_spectra` 启动噪声、VINTF 热点 offload 注册失败 | 分别属 A15–A21 已知开机项；B4/B9/B6 中记录为基线，不混淆为场景新增回归。 |
| `adbd service requested 'shell,...'`、`FastPrintWriter ... EPIPE` | 只读 `dumpsys`/adb 观测自身产生的系统日志；不计入场景失败关键词。 |
| **`Transfer while suspended`、`wakealarm fd failed`、`rpmsg_dev_probe ... -22` / `Assign memory protection call failed -22`** | **不是正常噪声**：B8 要求前后增量为 0；B10 按 S102-final 单次无害 unassign 口径单独解释，不用于 B8 豁免。 |

---

## 1. 分批人工/受控验收窗口顺序表

按“先无配件、再 USB 外设、再蓝牙/键盘、再充电/睡眠、再 SLPI、最后长稳”排布，避免相互干扰：

| 窗口 | 场景/项目 | 用户准备/动作 | ADB/观测方式 | 隔离要求 |
|---|---|---|---|---|
| 窗口 0 | 全部只读前置 | 无 | `./preflight-readonly.sh` | 每次窗口前后各跑一次 |
| 窗口 1 | **A13** 60/120Hz + **A14** 物理双击 + **B1** 四方向旋转/手动休眠恢复 | 裸机/手写笔；用户在设置切换刷新率、开启双击唤醒、灭屏双击、物理旋转四方向、手动电源键灭屏/唤醒 | `observe-window.sh` + 前后 `preflight` | 不插拔 USB/外设，不压测，不触发 SLPI |
| 窗口 2 | **A12** 拔电放电曲线 | 用户拔掉充电线，按屏幕/时间观察 `100→99→…` | 会断 USB ADB；用屏幕记录/无线 ADB；或观察结束接回后只读补采 | 单独窗口，避免未保存数据；不写电池节点 |
| 窗口 3 | **B4** 数字 USB-C 小尾巴（`0bda:4baf`）+ **B6** OTG 鼠标/U 盘 | 用户插 ASUS USB2.0 Audio / OTG 转接+鼠标+U盘，用系统 UI 播放/录音/操作 | 切 host 后 USB ADB 断；`observe-window` 期间留时间在结束前接回 PC，或用无线 ADB | 先记录 Wi‑Fi 基线；不与真实充电协议/B7 同轮 |
| 窗口 4 | **B5** 蓝牙耳机 + **A4** USB-C 模拟耳机（仅 A4 链路补齐后）+ **B4** 四扬声器/长时听感 | 用户开盒连接 `LILY PODS` 并播放；模拟转接头+耳麦；内置扬声器长播/唤醒 | `observe-window.sh B5-a2dp` 等（ADB 全程在线） | 听感必须人工确认；模拟耳机不可用数字 DAC 结果替代；不混键盘盖 |
| 窗口 5 | **B3** 键盘盖 | 用户接上实体键盘盖，并在 Nabu Extensions 打开 Enable keyboard | 前后 `preflight` + `observe-window.sh B3-keyboard` | **不与其他 pinctrl 项同轮混测**；盖子专属窗口 |
| 窗口 6 | **B7** 充电协商/温升/BCL 自然触发 | 用户用真实 PD/充电器插拔，观察充电曲线与温度 | `observe-window.sh B7-charge`（插拔时尽量保持 ADB；或按记录点补采） | 禁止人为过流/低电量/模拟温度注入；不压测 |
| 窗口 7 | **B8** 手动休眠/唤醒（→ **B11** 夜间关机跨天） | 用户手动电源键休眠/唤醒 1–3 次；B8 完成后按系统电源菜单关机隔夜，次晨开机 | `preflight --only B8` 前后 + `analyze-suspend-delta.sh`；B11 用前后 `preflight` | **独占**：不做 B10 SLPI 重启、不压测、不反复插拔 USB；B8 与 B11 顺序执行，B8 先完成 |
| 窗口 8 | **B10** SLPI/hexagonrpcd 重发现与传感器精度 | 父代理受控执行既有脚本；期间用户不操作 | 前后 `preflight --only B10`；本工具**不执行触发** | 独占；不与 B8 同轮；结束若触发失败按脚本/父代理恢复流程处理，不自动强断电 |
| 窗口 9 | **B9** 长时 load / reboot soak | 父代理确认后执行既有 `b9-soak.sh`；用户保持供电/网络稳定 | 只读基线前后；load/reboot 脚本产物 | **最后独占**；不含充放电循环；不与其他项交叉 |
| 全程 | **A1** 相机录像/变焦/长稳、**A4** 模拟耳机全链路 | 用户在 Aperture / 系统 UI 手动操作；A4 先按专项补代码 | `observe-window.sh A1-...` / `A4-...`，不自动开相机 | 避开用户占用相机/屏幕的时段；相机专项单独确认 |

---

## 2. A 组剩余项与人工确认项

### A1 相机录像 / 变焦 / 长稳（S102-final v6 剩余场景回归）

- **当前证据**：S102-final v6 已实机通过 QTI Spectra/CamX 双摄实时预览、前后摄切换、3A/AF 与 3264×2448 硬件 JPEG 实拍（前/后摄均出真实 JPEG，`vendor.camera.provider` 不崩溃）；`ro.hardware.camera=qcom`，4 个逻辑相机设备、16 个 `/dev/v4l-subdev*`、`camera.qcom.so` HMI init 0。剩余：**录像、变焦、长稳**未做 B 组场景回归。
- **当前盘点**：`ro.hardware.camera=qcom`；`vendor.camera.provider` running（本次 PID 1158）；4 camera devices；16 subdev；`/data/local/tmp/s102_camera2_capture` 与 `/tmp/s102_camera2_capture` 存在（辅助 NDK 探针，曾只用于早期枚举验证，不能替代 Aperture 实拍/录像验收）；Aperture `org.lineageos.aperture` 已安装；无正在占用相机的客户端（Device 0–3 closed）。
- **测试前准备**：关闭其他相机应用；确认电量>30% 或接充电；`./preflight-readonly.sh --only B10`?（A1 不在 B 选项内，直接跑默认 preflight 记录基线即可）。
- **步骤（由用户/父代理手动操作，脚本不自动打开相机）**：
  1. 运行 `./preflight-readonly.sh --out-dir /home/qtx/s110-work/scenario-results/a1-before`。
  2. 另开终端运行 `./observe-window.sh A1-camera-soak 600 --out-dir /home/qtx/s110-work/scenario-results/a1-observe`。
  3. 用户打开 Aperture：前/后摄各录像 30–60 秒（含开始/停止、播放回放）；切换前/后摄；双指变焦/多档变焦并录像；连续预览+切换+实拍约 10–15 分钟。
  4. 停止观测后运行 `./preflight-readonly.sh --out-dir /home/qtx/s110-work/scenario-results/a1-after`，核对 `summary.txt`、`logcat-delta.log` 与 `dmesg`。
  5. 若需复测静态抓拍，父代理可在受控相机窗口使用既有 S102 工具/日志流程（参考 `S102-final/raw/verify-v6-coldboot-aperture.log`）；不要在本只读盘点轮自动执行相机程序。
- **通过判据**：前后摄录像生成可播放 MP4（时长/大小真实）；变焦平滑、不黑屏/卡死、对焦可收敛；提示无 “Camera not available”/provider 崩溃；`vendor.camera.provider` PID 前后不变（或至少无异常重启）、`Number of camera devices: 4` 维持；`/data/tombstones` 增量 0、logcat fatal/ANR 0；内核 `ife`/`a5`/`lrme`/`cpas-cdm` 中断计数在录制期间递增；用户确认画质/色彩/方向正常。已知 `CHIUSECASE` 枚举 INFO 与 `msm_npu __setup_irq` 基线告警不计失败。
- **证据归档**：`a1-before/summary.txt`、`a1-observe/summary.txt`、`a1-after/summary.txt`、录像/照片文件（用户 DCIM 导出清单）、相机 provider 状态与中断计数片段。

### A4 USB-C 模拟耳机（Audio Adapter Accessory）

- **当前证据**：A4 模拟音频链路仍有代码缺口（见待修复清单 A4：MBHC 误报、`accessory_mode-audio`/FSA4480 Audio 模式/WCD934x typec mux、`SLIMBUS_6_RX`、外部设备 profile、policy `Wired Headset Mic` 等；临时禁用 MBHC 补丁 0002 尚未集成）。当前仅完成数字 USB Audio 的 `IModule/usb` 与 primary 端口清理（S96），与模拟耳机无关。
- **当前盘点**：Type-C partner `accessory_mode=none`；`typec/port0` 当前活动角色 `[device]`/`[sink]`；无模拟耳机/数字 DAC 在线；`fsa4480` I2C 驱动存在、4 颗 CS35L41 存在；输入设备有 `Xiaomi Pad 5 Headset Jack`（event0），但无 jack 插入事件证据。
- **测试准备（仅代码补齐后）**：无源 USB-C 转 3.5mm 模拟转接头（内无 DAC，支持耳机+麦克风）+ 3.5mm 耳麦；不用 ASUS `0bda:4baf` 数字小尾巴代替。测试前先完成 A4 专项代码修复/回归。
- **步骤**：`./preflight-readonly.sh --out-dir .../a4-before`；用户插入无源模拟转接头并播放/录音；`./observe-window.sh A4-analog 120 --out-dir .../a4-observe` 期间用户用系统 UI 播放音乐、用录音机从耳麦录音；拔出重复一次；结束后 `./preflight-readonly.sh` 对照。
- **通过判据**：Type-C `accessory_mode=audio` 或对应模式出现；`/proc/asound/cards`/ALSA 出现耳机/耳麦设备；AudioPolicy 路由出现 `Wired Headset`/耳机输入且无 `APM failed`/新 MBHC 误报；左右声道与麦克风录音可听可用；插拔后扬声器自动恢复；拔出后无残留耳机路由；无 tombstone/服务崩溃。
- **红线**：模拟链路未补齐前只能记录“未就绪/代码缺口”，不能用数字 USB DAC 成功代替 A4 通过；不写 sysfs/不运行混音器写命令；当前窗口中如出现 `Impedance detect ramp error`/`MONO plug` 属已知 A4 缺口，如实记录。

### A12 电池满电 100% 与拔电下降曲线

- **当前证据**：S107 实机由 `99/Charging` 变为 `capacity=100`、`charge_counter=8720000`（=设计容量）、`health=Good`（当时较暖）；S110 本次只读盘点已出现 **`status=Full`、`capacity=100`、`charge_counter=8720000`**，同时仍接 USB（`pm8150b online=1`、`usb_type=Unknown [SDP] DCP CDP`、`current_max=1,300,000`、`tcpm voltage_now=5,000,000`、`ln8000 status=Charging`、`input_current_limit=3,050,000`、`constant_charge_voltage=4,470,000`），`dumpsys battery` `status: 5`、`level 100`、`Charge counter 8720000`。当前 `health=Cool` 与 `temp=130`（13.0°C，环境偏冷；不是故障，记录温度即对比 S107 `Good`）。
- **剩余待验**：**拔线后 `100→99→…` 单调下降**与 status 离开 Full/Charging 的真实时序。
- **步骤**：运行 `./preflight-readonly.sh --out-dir .../a12-before`（记录当前 epoch、status、capacity、charge_counter、temp）；用户拔掉充电线（**会断开 USB ADB**）；用户在屏幕/设置按时间记录电量 100→99→98…（或启用无线 ADB 后用 `observe-window.sh A12-unplug 600` 观测）；每次接回电脑后只读补采 `./preflight-readonly.sh --only B7 --out-dir .../a12-after-<n>`（注意重新插线可能改变充电状态，仅做记录点）。
- **通过判据**：满电达到 100% 且 `charge_counter` = 设计容量（已达成）；拔电后 capacity 从 100 正常降到 99 及以下，不卡 99/不虚高；`charge_counter` 随放电下降；status 从 Full/Charging 进入 Discharging；无电量跳变/异常温度；重插电后能恢复充电。若下降曲线持续异常，把时间序列与 `dumpsys battery` 交 A12 专项定位。
- **红线**：不写电池/充电 sysfs、不人为制造低电量或过流、不用模拟温度；拔电期间不可同时做其他需要 USB ADB 的窗口。

### A13 刷新率 60/120Hz 与触控/笔手感

- **当前证据**：S107：`dumpsys display`/DRM 暴露 119.99995Hz 与 59.999973Hz 两档，`settings` 的 `peak_refresh_rate/min_refresh_rate` 实测 SurfaceFlinger `activeMode` 在 60.00/120.00Hz 切换，60Hz 下 `screencap` 生成 1600×2560 非黑 PNG，无 `nt36523` 报错；无 90Hz 档。**S107 报告口径：无 90Hz 属面板/模式定义事实（dumpsys display 与 DRM 仅两档 1600×2560），不把 90Hz 作为缺失档位或验收项**；本项只验 60/120 两档。
- **当前盘点**：`activeMode 120.00Hz`；支持 fps `119.99995/59.999973`（各出现两次，对应 display/override）；DRM eDP/DSI modes 两行 `1600x2560`；`accelerometer_rotation=1`、`user_rotation=1`、`peak_refresh_rate=null`、`min_refresh_rate=null`；屏幕当前 OFF/Dozing（测试时由用户点亮）。
- **步骤**：运行 `./preflight-readonly.sh --out-dir .../a13-before`；`./observe-window.sh A13-refresh 90 --out-dir .../a13-observe`；用户在设置（显示/刷新率）切到 60Hz，用系统 UI 滑动、手指多点触控、手写笔书写/悬停，再切回 120Hz 重复；如系统无 UI 开关，由父代理用现有设置流程切换（不在本工具内写设置）；最后确认恢复 120Hz。结束后 `./preflight-readonly.sh` 与 `screencap` 对照。
- **通过判据**：60/120 两档均稳定生效，`activeMode`/`DisplayDeviceInfo` 与实际档位一致；无黑屏、闪烁、花屏、明显掉帧/断触；触控与手写笔在 60 与 120 档均无跳点/笔迹断裂/同步异常（人工手感）；60Hz 下截屏 1600×2560 非黑；dmesg 无 `nt36523`/panel/pen sync 报错；结束时恢复 120Hz。
- **红线**：不写 `settings`/sysfs；若需要复现设置页不可用，只记录并交父代理按 S107 命令经验处理，不在只读窗口执行。

### A14 双击唤醒（dt2w）物理实测与笔/s2idle 回归

- **当前证据**：S107：`/sys/touchpanel/{double_tap,fod_status,game_mode,pen,pen_gen2_force}` 上线，`double_tap` 1/0 读写回读成功，dmesg 出现 `double tap to wake enabled/disabled`/`Enabled touch wakeup gesture`，电源键灭屏/亮屏冒烟 `Awake→Dozing→Awake` 无异常；物理双击与笔/s2idle 回归待人工。
- **当前盘点**：`double_tap=0`、`fod_status=0`、`game_mode=0`、`pen=1`、`pen_gen2_force=0`；当前 `mWakefulness=Dozing`、`mState=OFF`。**注意：当前双击唤醒开关是关闭状态，物理双击前需用户先在系统设置/Nabu Extensions 中手动开启**（本工具不写 sysfs）。
- **步骤**：`./preflight-readonly.sh --out-dir .../a14-before`；`./observe-window.sh A14-dt2w 90 --out-dir .../a14-observe`；用户在 UI 开启双击唤醒（确认只读 `double_tap=1`），按电源键灭屏，等待 2–3 秒后物理双击屏幕（用指肚正常双击）；确认点亮并解锁；再做一次灭屏后电源键唤醒；触控笔在亮屏后书写/点击确认；如条件允许让设备进入短时 s2idle（见 B8 窗口注意）后唤醒，检查触控/笔仍正常。结束后 `./preflight-readonly.sh` 对照（记录 `double_tap` 状态）。
- **通过判据**：开启后只读回读 `double_tap=1`；物理双击屏幕能唤醒（`mWakefulness` 从 Dozing/Awake 正确变化，屏幕点亮且触控响应）；dmesg/logcat 出现 `double tap to wake enabled`/`touch wakeup gesture` 相关事件且无新报错；关闭双击开关后不再误唤醒（用户切回）；笔在唤醒后书写/悬停正常；s2idle 唤醒后触控/笔无异常；无触摸驱动报错/崩溃。
- **红线**：不写 `double_tap`/touchpanel 节点、不注入 `input` 事件；双击必须由用户物理完成；当前 `double_tap=0` 不能直接判定“失败”，需用户先开启后测。

---

## 3. B 组场景逐项验收

> 每项开始前：`./preflight-readonly.sh --only <项> --out-dir .../<项>-before`；结束后相同路径 `-after`，并保存 `observe-window.sh` 输出摘要。只有脚本观测没有人工确认时，状态写“观测通过/待人工确认”，不能写“实机通过”。

### B1 屏幕最终验收：四方向物理旋转 + 休眠后传感器恢复

- **已有证据**：整屏实拍已通过（S80/S81），多点触控已通过（2026-12-24 用户实机反馈）；S96 已上游 FastRPC TASK_FREEZABLE/SSR unassign、传感器 HAL 重发现/200Hz/方向 pitch+roll 修复；本次待验剩余是**物理四方向旋转**与**休眠唤醒后传感器事件持续推进**。
- **当前盘点**：`accelerometer_rotation=1`、`user_rotation=1`；5/5 硬件传感器 running（lsm6dso accel/gyro max 200Hz、ak0991x mag 100Hz、tcs3701 light、Rotation Vector 200Hz）；`hexagonrpcd` running pid 1485、`sensors-hal-nabu` running pid 1166、`/dev/fastrpc-sdsp` present；suspend_stats success=0/fail=0（尚未发生）；注意当前屏幕 Dozing，`dumpsys sensorservice` 真实缓存最近 50 帧时间戳仍为 19:39（ts 2856.96→2865.87s），这是屏幕关闭/无新订阅时的缓存，不是传感器已停更；旋转时点亮屏幕并由前台应用/方向监听器触发后应看到时间戳推进。
- **步骤**：
  1. 运行 `preflight --only B1` 留 before；另开终端 `./observe-window.sh B1-rotation 120 --out-dir .../b1-observe`。
  2. 用户解锁并保持桌面/设置页面亮屏，按平板物理方向依次竖直→向左横屏→倒置→向右横屏旋转（每个方向停留 5–8 秒），记录屏幕是否旋转到对应方向。
  3. 保持自动旋转打开（只读核对 `settings get system accelerometer_rotation`=1），由用户按电源键灭屏/再唤醒（或等待短时休眠）重复 1–2 次；观察唤醒后旋转与触控恢复。
  4. 运行 `preflight --only B1` after；查看 `observe-window` 摘要里的 `rotation_sequence`、`user_rotation`、`wakefulness_sequence`、`sensor_ts_last` 是否推进，以及 `dmesg`/logcat 无 SLPI 崩溃、无 `-22` 风暴。
- **通过判据**：四个物理方向都能正确自动旋转并保持应用/桌面方向一致（人工观察+`user_rotation`/SF 状态变化）；休眠/唤醒后触控、自动旋转、5 个传感器仍 running，`last_ts` 在亮屏/旋转期间持续前进；`hexagonrpcd` PID 无异常反复变化、无 `NabuSensors` 崩溃、无 tombstones 增量；`suspend_stats` 若实际进入 s2idle 则 success 增长/fail=0；照片/屏幕视觉无异常。
- **排除与红线**：`Nl80211Native band 8/16`、首次启动噪声、A8 WiFi Error -3、A22 drmhwc 多 cursor 不属 B1；不注入 input/不写设置；物理旋转与电源键由用户操作。休眠深度不够仅产生 Dozing 时不要误判传感器失败，可在 B8 独立窗口做实际 s2idle 复测。

### B3 键盘盖原生驱动完整功能

- **已有证据**：S60 `hid-xiaomi-keyboard`/`xiaomi_keyboard` 已加载；S78 已接通键盘开关（`xiaomi_keyboard_enabled` 0/1，默认关闭），旧端口服务适配完成，UI 开关/重启保持关闭通过；**真实键盘盖物理在位、实键/手势/Fn/触控板、合盖断电与开盖唤醒、启用后通知回归未实测**。S78 明确要求不与其他 pinctrl 项同轮混测。
- **当前盘点**：`xiaomi_keyboard_enabled=0`；`/sys/bus/hid/devices` 为空、无 `/dev/hidraw*`、`keyboard_hid_3206=0`；输入设备仅有 `gpio-keys`（`Handlers=event3 xiaomi-kb-lid`）、`pm8941_pwrkey/resin`、`Headset Jack`、`NVTCapacitiveTouchScreen`、`NVTCapacitivePen`；`Hall Effect Sensor` IRQ 141 计数 0；无 `MiKB` IRQ 行；说明**当前无实体键盘盖或未启用**。
- **测试准备**：实体小米平板 5 键盘盖（含触控板/磁吸触点）；用户可在 Nabu Extensions 打开 “Enable keyboard”；保持槽 A 测试环境。窗口内不并行做其他 pinctrl/相机/传感器触发项。
- **步骤**：
  1. `preflight --only B3` before；确认顶栏 USB 通知/设置入口（S78 流程：下拉通知栏查看 USB 选项）。
  2. 另开终端 `./observe-window.sh B3-keyboard 120 --out-dir .../b3-observe`。
  3. 用户吸合键盘盖，在 Nabu Extensions 打开 Enable keyboard（系统 UI 操作）；查看 `xiaomi_keyboard_enabled` 变为 1、HID 枚举出现 `0003:3206:3FFC...`/`hidraw`/相应 `input` 设备（预期 handler `xiaomi-kb-lid` 之外的键盘 event）。如无盖时启用开关，确认不会误报/枚举不存在的键盘设备，并记录通知/接口行为。
  4. 用户依次按键（字母/空格/回车/Fn/厂商键）、使用触控板移动/点击/滚动，输入到记事应用确认；合盖观察屏幕熄灭/锁屏与键盘 MCU 断电，再开盖确认唤醒与重新连接；结束关闭/保持用户所需状态。
  5. `preflight --only B3` after 与观察摘要对比。
- **通过判据**：真实键盘盖在位时启用开关能自动枚举键盘/触控板（HID `3206:3ffc` 出现，input/evdev 节点存在，无重复/幽灵输入）；实键无乱码/丢键、Fn 与厂商键符合预期、触控板点击/移动/滚动正常；合盖后屏幕按策略断电/休眠、开盖能唤醒并恢复键盘；无盖时启用开关不产生错误输入/异常中断风暴；通知/USB 入口按 S78 回归正常；`xiaomi_keyboard_enabled` 开关与持久化符合预期；无 pinctrl 冲突报错/无 tombstone。
- **红线**：不写 `xiaomi_keyboard_enabled` sysfs、不发 input；开关只由用户系统 UI 点选；不要在其他 pinctrl 项测试同一轮混测；无实体盖时只能记录“缺配件”，不能伪造通过。

### B4 四扬声器、功放保护、外接音频、长时播放及唤醒回归

- **已有证据**：S58 内置扬声器+双通道麦克风回环通过；S92 休眠唤醒后回环复验通过（遗留 SLIM QMI 约 42s 超时/末端 1 次 underrun）；4 颗 CS35L41 功放与 FSA4480 已绑定但四路功放保护未在播放中逐路证明；数字 USB-C 小尾巴 ASUS `0bda:4baf` 在 2026-12-24 22:00 曾枚举成功（UAC、ALSA card1、`pcmC1D0p`/`pcmC1D0c`），但 APM 报 `APM failed to make available device ... error=1`；S96 已改 `audio_policy_configuration.xml` 引入 `usb_audio_policy_configuration.xml`、移除 primary 残留 USB 端口、声明 `IModule/usb`，当前策略 `Hardware modules (4)` 含 `usb`、`primary` 无 A2DP/USB 残留，**尚未重新插入小尾巴实测播放/录音路由**。模拟耳机见 A4（代码缺口）。
- **当前盘点**：无 0bda:4baf/其他 USB 设备（仅 root hub `1d6b:0002/0003`）；`/proc/asound/cards` 仅 card0 `sm8150 - Xiaomi Pad 5`；`snd-usb-audio` 驱动已注册；`typec/port0-partner accessory_mode=none`、当前角色 `[device]`/`[sink]`；`usb` AudioPolicy 模块存在（Handle 18：`USB Device Out/In`、`USB Headset Out/In`、`USB Host Out`）；`bluetooth` 模块存在；`fsa4480` 与 4×`cs35l41` I2C 驱动存在；当前 `logcat` `APM error=0`。
- **测试前准备**：4 颗扬声器功能需安静环境人工听感，用户准备内置音乐/系统声音并控制音量；数字小尾巴测试需 ASUS USB2.0 Audio（`0bda:4baf`）与 USB-C OTG/转接条件（切 host 会断 USB ADB，见 0 节）；模拟耳机需无源转接头但仅 A4 补齐后测；长时播放需 30 分钟以上并保持供电稳定。
- **步骤**：
  - **内置四扬声器/长时/唤醒**：`./preflight-readonly.sh --only B4 --out-dir .../b4-before`；`./observe-window.sh B4-speaker 1800 --out-dir .../b4-speaker`（或分段 600s 多次）；用户播放音乐/声道测试（优先由用户通过系统 UI；如父代理使用既有受控音频工具需单独确认，不在只读轮执行），逐一确认四角扬声器发声、音量/平衡正常；锁屏/亮屏、短时休眠/唤醒检查回环/播放不中断；记录温度是否异常；结束后 after 对照。
  - **数字 USB-C 小尾巴**：`./preflight-readonly.sh --only B4` before；运行 `./observe-window.sh B4-dac 180 --out-dir .../b4-dac`（窗口期间 USB ADB 会断，脚本容忍并记录，**结束前接回 PC**）；用户插入 `0bda:4baf` 小尾巴→系统应出现 USB Audio 设备/选择音频输出→播放音乐并确认从耳机发声→用录音机/应用通过小尾巴麦克风录音→拔出确认恢复内置扬声器；结束 after 结束后检查日志缓冲（`logcat -d -T` 均在窗口保存，`logcat-full-at-end.log` 可查）。
  - **模拟耳机**：见 A4；未补齐前仅登记前置缺失。
- **通过判据**：
  - 内置四扬声器：用户确认四颗扬声器均有声音、无破音/明显失衡，播放长时无爆音/功放保护误触发、无音频服务重启；休眠唤醒后播放/录音恢复正常（可接受已知 SLIM QMI 偶发超时与非连续 underrun，记录次数与是否恢复）；无 tombstone/文件系统/热失控。
  - 数字小尾巴：USB 出现 `0bda:4baf`；`/proc/asound/cards` 出现对应 USB Audio card（card1）与 PCM 播放/录音节点；AudioPolicy 路由出现 `USB_DEVICE`/`USB_HEADSET` 且实际播放从耳机出声、录音来自其麦克风；**无新增 `APM failed to make available device`**、无 APM/audio HAL 崩溃；拔出后自动回到内置扬声器。
  - 模拟耳机：只有 A4 全链路补齐且插入/播放/录音/拔出均通过才算通过；数字 DAC 通过不能替代。
- **排除与红线**：`cs35l41` 回退文件名缺失、`A17` 开机音量曲线/StreamHal 日志、`S92` 历史 SLIM QMI 超时属已知基线，不作为新失败，但要记录频率；不写 sysfs/混音器、不自动播放声音；`observe-window` 只读；音频实际听感必须人工。

### B5 蓝牙配对、传输与音频（A2DP 自动切换）

- **已有证据**：S107：`ro.bluetooth.a2dp_offload.supported=false`、`vendor.audio.feature.a2dp_offload.enable=false`；AudioPolicy 4 模块中 `bluetooth`（Handle 34）含 `a2dp output`、`BT A2DP Out/Headphones/Speaker` 与 hearing aid，`primary` 不含 A2DP；配对设备 `LILY PODS` 当时 `STATE_DISCONNECTED`，开关蓝牙后仍离线，**实际耳机连接后自动输出切换未实测**。
- **当前盘点**：蓝牙 State ON；绑定设备 1 个：`LILY PODS`（MAC 掩码 `XX:XX:XX:XX:8A:C4`，BR/EDR Dual，已配对）；`ConnectionState: STATE_DISCONNECTED`；`active_a2dp_devices: []`；`Connected count: 0`（多项）；`A2dpOffloadEnabled: false`、`mA2dpOffloadEnabled: false`、`A2DP Source State: Enabled`、`A2DP Sink State: Disabled`；offload 属性 false/false；策略 `bluetooth` 含 A2DP、`primary` 无 A2DP。
- **测试前准备**：`LILY PODS` 耳机充电/开盒进入可连接状态；用户可在系统蓝牙设置点击连接；播放音源（本地音乐/视频声音）与录音/通话麦克风（如测 HFP）。不写蓝牙配置文件/不执行配对命令。
- **步骤**：`./preflight-readonly.sh --only B5 --out-dir .../b5-before`；另开终端 `./observe-window.sh B5-a2dp 120 --out-dir .../b5-observe`；用户打开耳机盒并连接（确认 `ConnectionState: STATE_CONNECTED`、`active_a2dp_devices` 非空、`Connected count` 增加），用系统音乐播放器播放音乐，确认声音是否自动切到耳机（不手动切输出）；测试暂停/继续/音量/下一曲（AVRCP）、如支持 HFP 做一次录音或语音输入；断开耳机确认回到扬声器；结束时 `preflight --only B5` after。
- **通过判据**：`LILY PODS` 稳定连接（CONNECTED），`active_a2dp_devices` 出现该设备；连接后系统音频输出自动切换到蓝牙 A2DP（无需手动选择），耳机实际有声音且扬声器静音；A2DP/AVRCP 播放控制与音量生效，断开后自动回扬声器；BLE/数据传输与 HFP 按设备能力回归无一连接即断/崩溃；`bluetooth_manager`/audio 无异常重启、无新增 fatal/tombstone；属性保持 offload false/false 且策略路由符合预期。
- **排除与红线**：`hci0 Frame reassembly failed (-84)` 历史开机 2 条不计；已知 A17 开机音频策略日志不计；不执行 `svc bluetooth`/`cmd bluetooth`/配对/取消配对命令；耳机连接/播放由用户 UI 操作；听感必须人工确认。

### B6 热点、Wi‑Fi Direct、蓝牙共存、OTG 与休眠恢复

- **已有证据**：Wi‑Fi STA 扫描/自动连接已验证（SSID `CMCC-9G6Q_5G` 5GHz，S84/S92 通过，S92 休眠后自动重连同 SSID 且 ping 网关通过）；S77 OTG U 盘枚举/挂载与 ADB 恢复通过；**热点、Wi‑Fi Direct/P2P、蓝牙共存、鼠标输入与 U 盘文件读写复核、休眠恢复复核待验**。热点 offload VINTF 缺失为已知 A20（`IPAHALService Failed to register IOffloadControl`），不因该启动日志直接判 B6 失败。
- **当前盘点**：Wi‑Fi enabled；SSID `CMCC-9G6Q_5G`，BSSID `18:3c:b7:5f:1c:c0`，5GHz 5220MHz，RSSI -61/-62 dBm（iw -61 dBm，WifiInfo -62），IP `192.168.1.247/24`，网关 `192.168.1.1`，Rx 390Mbps（Rx Max 866），WifiInfo `Link speed -1Mbps`（驱动/省电上报，iw rx 390.0 Mbit/s VHT-MCS4 80MHz），WPA2-PSK；无 P2P/热点当前激活；无 OTG 外设；所有 `sd*` 为内置 UFS LUN，`removable=0`，无可移动介质挂载行，无鼠标/键盘 USB HID。
- **测试前准备**：USB-C OTG 转接 + USB 鼠标 + U 盘（FAT32/exFAT，内容不敏感）；用于热点客户端/共存的第二台设备（手机/笔记本）；如需测 P2P/Wi‑Fi Direct 准备系统支持入口/应用；先记录当前 SSID/IP/网关（测试会改变网络，结束可手动重连原 SSID）。OTG/热点都会改变连接状态，**安排独占窗口**，先确认用户当前无远程会话依赖。
- **步骤**：
  1. `./preflight-readonly.sh --only B6 --out-dir .../b6-before`；记录 `wifi_iw_link`/`wifi_ip`。
  2. **STA/休眠**：`./observe-window.sh B6-wifi 120`，用户开关一次 Wi‑Fi或短时休眠/唤醒（只通过系统 UI/电源键），核对重新连接同一 SSID、IP/网关、ping/网页可达（可复用父代理只读/网络检测，不在脚本内执行写操作）。
  3. **热点**：用户系统设置开启移动热点（会断开 STA/改变 Wi‑Fi 角色），第二台设备关联热点并尝试访问本地/共享内容；记录 AP 开关、客户端关联、日志无驱动崩；`./observe-window.sh B6-hotspot` 全程观测。已知 A20 offload 注册失败单列，不阻断功能判断。
  4. **P2P/Wi‑Fi Direct**：用户通过系统入口发起搜索/连接（若有适配应用），观察 P2P 组建立与关闭；无应用时记录“入口/能力缺失”，不伪造通过。
  5. **蓝牙共存**：在 Wi‑Fi 连接时连接蓝牙设备（如 `LILY PODS`，需在线）并播放/传输，观察 Wi‑Fi 是否断连/吞吐异常；`Nl80211Native band 8/16` 为已知噪声，若仅该日志且功能正常不计失败，但如伴随断流/重连失败要记录。
  6. **OTG 鼠标/U 盘**：`./observe-window.sh B6-otg 180 --out-dir .../b6-otg`；用户切 USB host 插入鼠标（确认光标移动/点击/滚轮）、再插 U 盘（系统通知/文件管理器显示挂载，用户用系统文件管理器读取/写入复制一个小文件验证）；**本工具绝不挂载/读写 U 盘内容**，只从 sysfs/`/proc/mounts` 只读记录枚举；结束前接回 PC（窗口留足时间），结束后 `preflight --only B6` after 复核 Wi‑Fi STA 恢复与日志。
- **通过判据**：Wi‑Fi STA 在复核后连接同一 SSID/获取 IP/网关可达，扫描/重连/吞吐正常；热点可开启、客户端可关联并访问，关闭后 STA 可恢复；P2P/Wi‑Fi Direct 可发现/成组（或明确记录应用限制）；蓝牙与 Wi‑Fi 共存无断网/严重掉速/崩溃；OTG 鼠标 input event 出现且鼠标操作正常、U 盘在 sysfs 出现 removable 块设备并由系统正常挂载，用户可通过 UI 读写文件，拔出后无残留挂载/系统异常；休眠唤醒后 Wi‑Fi/OTG 恢复（OTG 需用户保持设备/重新接入）；无 tombstone/服务崩溃。
- **红线**：不写 `settings`/不开关 Wi‑Fi/蓝牙（除用户 UI 操作）、不执行 `cmd wifi`/`svc`/热点写命令；不挂载或 dd/echo 写 U 盘；热点/P2P 会改变网络，必须独占窗口并先记录原网络；OTG 会断 USB ADB，按 0 节处理。

### B7 充电协商、温升及 BCL 真实触发

- **已有证据**：基础充电/电量/健康正常；S60 以模拟温度注入验证 BCL Thermal HAL 三级 trip 与 soc=90 触发并恢复（历史验证方式，**不应在真实验收中重复人为注入**）；真实插拔/协议/过流/低电量未做。**禁止人为制造过流/低电量/模拟温度**。
- **当前盘点**：USB 在线（`pm8150b online=1`、`status=Full`、`usb_type=Unknown [SDP] DCP CDP`、`current_max=1,300,000` µA）；`tcpm` 在线 voltage 5,000,000 µV；`ln8000 status=Charging`、`input_current_limit=3,050,000` µA、`constant_charge_voltage=4,470,000` µV；battery `Full/100%/charge_counter=8720000/health=Cool/temp=130`（13.0°C）、`voltage_now=4,398,670` µV、`current_now≈4,882–6,835` µA；`dumpsys battery` 显示 USB powered true、`Max charging current≈5,859`、`status:5`、temperature 130；BCL 三热区 `pm8150b-bcl-lvl0/1/2` temp=0、trip0=1（passive）、cdev0 未绑定/NA；所有 cooling device `cur_state=0`；Thermal Status=0；最高温区约 25–26°C（cpu 区），电池 13°C。
- **测试前准备**：真实 USB-C PD/快充充电器（支持协议按用户手头设备；至少原厂/可靠 5V/9V 档）与线缆、可读充电电流/电压的记录方式（本工具只读采 sysfs/`dumpsys battery`）；室温平稳；记录起点。不接假负载/不做短路/不人为加热或冷却。
- **步骤**：`./preflight-readonly.sh --only B7 --out-dir .../b7-before`；`./observe-window.sh B7-charge 300 --out-dir .../b7-observe`；用户按真实充电场景插拔充电器、如支持观察 PD 档位切换/从低电量正常充到满（低电量需自然放电或用户既有使用，不可人为造短路/过放）；记录插拔时间点、充电电流/电压、battery temp、charger temp/最高温区、BCL 三区状态、cooling 状态；对真实 BCL trip：**只有在自然高温/大电流工况出现时才记录**，若整个窗口未自然触发，判据写“未自然触发/未验证”，不得用注入补“通过”；结束 `preflight --only B7` after。
- **通过判据**：充电器插拔/协议切换被系统识别，充电电压/电流/输入限流合理、能正常进入/退出充电；温升在安全范围（无热失控/过热关机/烫手异常），Thermal Service 状态与冷却设备按预期工作；若自然触发 BCL，记录 trip 级别、对应温度/电流与恢复（无死机/无法充电）；充电/放电时电池 status/capacity/health 合理；无 charger 驱动报错/崩溃、`dmesg` 无新增 charger fault。
- **红线**：绝不写 `emul_temp` 或任何 charger/BCL/sysfs 节点；不人为制造过流、不短路、不低温/高温加热；不刻意深度放电到危险低电量；若观察到设备异常发热/鼓包气味立即停止并由用户物理断开电源。

### B8 10 次休眠唤醒、休眠期告警清理与键盘盖唤醒回归

- **已有证据**：S82/S92 曾完成离电 8h17m 待机（light doze 8h06m、维护唤醒），但遗留 `ln8000` 挂起期 `i2c-1: Transfer while suspended`、`HealthLoop wakealarm fd failed`、SLPI/hexagonrpcd SSR 与 `alarmtimer -16`；S96 已合入 fastrpc TASK_FREEZABLE+SSR unassign、ln8000 suspend 取消 charge/status work、HealthLoop 跳过复位 timerfd；S102-final 已修 fastrpc 跨 SSR 复用 SDSP 内存；**尚未做新基线休眠循环验证**。
- **当前盘点**：`/sys/power/suspend_stats` 存在（`/sys/kernel/debug/suspend_stats` 不存在）；`success=0`、`fail=0`、所有 `failed_* =0`、last_failed 空；`wakefulness=Dozing`（当前屏幕关闭）；`hexagonrpcd` running pid 1485；`sensors-hal-nabu` running pid 1166；`/dev/fastrpc-sdsp` present；当前 `dmesg` `Transfer while suspended`=0、`wakealarm fd failed`=0、`Assign memory protection call failed -22`=0、fatal=0；tombstones 100、ANR 0。
- **步骤（手动或父代理受控，脚本不触发休眠）**：
  1. `./preflight-readonly.sh --only B8 --out-dir /home/qtx/s110-work/scenario-results/b8-before`。
  2. 用户按电源键灭屏，保持设备静置 60–180 秒（不插拔 USB、不运行高负载应用；避免与 B10 同轮），再按电源键或物理方式唤醒；建议重复 1–3 次（验收可扩展到 10 次，由父代理分轮记录）。若键盘盖已在 B3 验收，可在受控条件下测一次合盖/开盖唤醒并单列。
  3. 唤醒后立即 `./preflight-readonly.sh --only B8 --out-dir /home/qtx/s110-work/scenario-results/b8-after`。
  4. 运行 `./analyze-suspend-delta.sh /home/qtx/s110-work/scenario-results/b8-before /home/qtx/s110-work/scenario-results/b8-after`，保存输出；也可用 `./observe-window.sh B8-suspend 180 --out-dir .../b8-observe` 一次性生成 `before/` 与 `after/` 后执行 `analyze-suspend-delta.sh .../b8-observe/before .../b8-observe/after`。
  5. 若需要更长时间的受控休眠循环，由父代理在独立窗口用既有方案执行并保留每轮 `preflight` 目录后逐轮跑 `analyze-suspend-delta.sh`；本工具绝不自动休眠/唤醒/关机。
- **通过判据**（`analyze-suspend-delta.sh` 输出 `RESULT: PASS`，退出码 0）：
  - `suspend_stats.success` 增量 > 0（确认真实进入过 suspend，不只是亮屏 Doze）；`fail` 与所有 `failed_*` 增量为 0；
  - `boot_id` 前后一致（窗口内没有非计划整机重启）；
  - after 中 `vendor.hexagonrpcd-sdsp=running`、`vendor.sensors-hal-nabu=running`、`fastrpc_sdsp=present`；
  - `dmesg` 新增 `Transfer while suspended`=0、`wakealarm fd failed`/`HealthLoop wakealarm`=0、`rpmsg_dev_probe ... -22` 或 `Assign memory protection call failed -22`=0；
  - 人工确认唤醒后屏幕/触控/笔/传感器/USB ADB/Wi‑Fi/音频正常；`/data/tombstones` 与 ANR 无增量；如做键盘盖恢复，合盖/开盖唤醒符合期望；无 `alarmtimer -16` 新增（如有请记录并归 S96/B8 复核，不忽略）。
- **异常恢复与红线**：若休眠后无法唤醒，先由用户长按电源键（约 10–15 秒）尝试正常重启/恢复，或按设备原厂组合键流程；本工具不自动强制断电、不下发重启/关机命令；**B10 SLPI 测试与 B8 不同轮交叉**；B9 load/重启 soak 也不在同一轮；不做充放电循环；不写任何 sysfs/服务控制。
- **注意**：仅按电源键亮灭屏可能只进入 Doze 而不进入 s2idle，`suspend_stats.success` 不增时应由用户在安静条件等待更久/由父代理在确认后执行真正 suspend 循环，不能伪造 PASS。

### B9 长时稳定性、热管理与服务恢复

- **已有证据**：S71 恢复 Widevine L3 后首启 202s/重启 98s 无接口重试/ANR/应用崩溃；S96 已准备 `b9-soak.sh` 并通过只读 `--mode check` 实机基线 PASS（Wi‑Fi/ping/DNS/HTTP 204 通过，8 项关键服务在线，tombstones 基线 100 且增量 0，ANR 0，dmesg fatal 0）；`load`/`reboot`/`full` 与充放电循环尚未执行（充放电不在 B9 范围）。
- **当前盘点**：`loadavg=0.70 0.58 0.37`，`MemAvailable≈6.92GB`，最高温区（facts 12:45:03）`25300 mC @ cpu5-bottom-thermal`；`40-thermal-stability.txt` 同刻逐区最高 `26100 mC @ cpu6-top-thermal`（温度采样波动），battery temp 13.0°C；Thermal Status 0；cooling devices 全部 cur=0；CPU 频点 `cpu0 1.04/1.79G`、`cpu4 1.50/2.42G`、`cpu7 2.84/2.84G`（gov schedutil）；`tombstones=100`、`ANR=0`、`logcat fatal=0`、`dmesg fatal=0`、crash buffer 0；Wi‑Fi 在线；关键服务（system_server/surfaceflinger/audioserver/cameraserver/mediaserver/wificond/vendor.qseecomd/keystore2/sensors HAL/hexagonrpcd/camera provider/USB HAL）running；失败日志统计中 WiFi Error -3 当前缓冲 0、APM error 0、drmhwc cursor 0（仅当前保留缓冲，A22 历史刷屏仍按待修复项）。
- **测试前准备**：用户确认独占时间窗口（建议 30 分钟 load，随后可选 5 轮重启 soak；重启会中断 ADB、改变运行态，必须确认无重要任务）；保持充电/网络稳定；本工具不执行压测/重启。已有脚本路径：`/home/qtx/nabu-ack73/reports/bringup/runtime/S7/S96-npu-b9/b9-soak.sh`（设备上无该脚本，只在主机执行）。
- **计划说明（仅父代理在用户确认后受控执行，本只读轮不执行）**：
  - 先跑 `./b9-soak.sh --mode check --serial 2d3c290a --out-dir .../b9-check` 复核只读基线（S96 已有 PASS 记录；check 模式只读，无压测/重启）；
  - 负载窗口参考命令（**非本轮执行**）：`./b9-soak.sh --mode load --serial 2d3c290a --duration-sec 1800 --interval-sec 15 --workers 4 --mem-mb 256 --out-dir .../b9-load`；默认 `--max-temp-mc 88000` 安全阈值，异常自动中止并清理远端负载；全程监控降频、温控、网络、服务重启/ANR/崩溃；
  - 重启 soak 参考（**需额外明确确认**）：`./b9-soak.sh --mode reboot --serial 2d3c290a --reboots 5 --out-dir .../b9-reboot`（`--reboots 0` 仅 dry-run）；
  - 本工具在窗口前后用 `preflight --only B9` 留只读基线，并在 soak 后额外采集 `tombstones/anr/fatal/关键服务/温度/网络` 对比；**不包含充放电循环**。
- **步骤（只读部分）**：`./preflight-readonly.sh --only B9 --out-dir .../b9-before`；父代理按上节执行 check/load/reboot 后 `./preflight-readonly.sh --only B9 --out-dir .../b9-after`；如仅做只读基线，可直接看 `summary.txt` 与 `scenarios/scenario-B9.txt`。
- **通过判据**：热管理：负载下温度受控、不超过安全阈值、无热关机/热失控，CPU/GPU 频率/温控行为合理；稳定性：load/reboot 期间无新增 tombstone/ANR/FATAL/Oops/panic、无关键服务异常重启（init 计数与 PID 观察）、无内核 `vermagic`/Unknown symbol/新增驱动崩溃；网络：ping/DNS/HTTP（S96 脚本基准）保持通过、无持续接口重试/断网；恢复：soak/重启后 Wi‑Fi、传感器、音频、USB ADB、相机 provider、NPU/FastRPC 服务恢复正常（可结合 A11/NPU 回归）；用户确认日常 UI 流畅无异常。A8 WiFi Error -3、A22 drmhwc 等已知未闭环项记录计数，不混作新故障但需在报告标注。
- **红线**：本工具不启动负载/不重启/不关机；load/reboot 只能由父代理在用户确认后通过现有 `b9-soak.sh` 在独占窗口执行；不要做充放电循环；不与其他窗口并发。

### B10 传感器精度、功耗与 SLPI/hexagonrpcd 重发现

- **已有证据**：S102-a10-b10 + S102-final：`hexagonrpcd` 重启自动重发现通过（`boot_id` 不变、`sensors-hal` PID 未重启、`lsm6dso` 事件流恢复、`-22` 增量 0）；`slpi-restart` 经 fastrpc 跨 SSR 保留 SDSP 内存补丁后通过，S102-final 实测出现 `Reusing already assigned SDSP reserved memory`，8 秒内 `SSC rediscovery restored 5 sensor(s)`、时间戳 71.55s→108.37s，`-22` 由 600 次/秒风暴降为单次无害 unassign（delta=1）；多余 `stepcounter.xml`/`stepdetector.xml` 权限已移除。剩余：休眠恢复、长期精度/功耗（本轮只读盘点不触发重启）。
- **当前盘点**：5/5 硬件传感器 running（`lsm6dso` 加速度/陀螺 max 200Hz，`ak0991x` 磁力 max 100Hz，`tcs3701` 光感 on-change，`Rotation Vector` max 200Hz；AOSP 合成传感器亦列出）；`vendor.hexagonrpcd-sdsp` running pid 1485；`vendor.sensors-hal-nabu` running pid 1166；`/dev/fastrpc-sdsp` present；`dmesg Assign memory protection call failed -22`=0；`logcat NabuSensors/NabuSsc` 9 条均为启动发现/5 传感器暴露正常日志；当前缓存 lsm6dso 最近 50 帧 ts 2856.96→2865.87（19:39，屏幕关闭 Dozing 下缓存不刷新；亮屏/订阅后应推进）。
- **测试工具探测**：本机归档脚本 `/home/qtx/nabu-ack73/reports/bringup/runtime/S7/S96-sensors-rot/b10-slpi-rediscovery-test.sh` 存在（`60-tools.txt`）；设备 `/vendor/bin/ssc_probe` 存在；设备 `/data/local/tmp` 无 `b10-slpi-rediscovery-test.sh`。本次只只读检查了脚本逻辑（拒绝无 `--i-understand-restarts-slpi` 运行、默认 `--mode hexagonrpcd`，另有 `--mode slpi-restart` 会写 remoteproc state；本工具包**不执行**这些触发）。
- **步骤（仅父代理在获准独占窗口执行）**：
  1. `./preflight-readonly.sh --only B10 --out-dir .../b10-before`；记录 boot_id、hexagonrpcd/sensors-hal PID、5 传感器状态与 maxRate、`dmesg` `-22` 计数。
  2. 父代理按 S102 流程在用户确认的独立窗口执行现有 `b10-slpi-rediscovery-test.sh --i-understand-restarts-slpi --mode hexagonrpcd`（先测温和路径；`--mode slpi-restart` 会写 `/sys/class/remoteproc` 触发 SLPI 重启，需更高确认并避开 B8/B9 窗口；脚本需要 `su` 可用）。
  3. 结束后立即 `./preflight-readonly.sh --only B10 --out-dir .../b10-after`，并用 `observe-window.sh` 或 `dumpsys sensorservice` 只读确认 5 传感器 running、last_ts 在亮屏订阅时推进；用 `/vendor/bin/ssc_probe`（既有只读采样工具，由父代理受控运行）核对静止精度/四元数 pitch/roll、采样率；记录电池电流/温度估算长期功耗趋势。
- **通过判据**：重发现：`boot_id` 不变、`sensors-hal-nabu` PID 未重启（或按脚本预期仅 hexagonrpcd 变化），`hexagonrpcd` running、`/dev/fastrpc-sdsp` 存在、5/5 传感器恢复且 `last_ts` 推进、`NabuSensors` 输出 `SSC rediscovery restored 5 sensor(s)`（或等价恢复日志）；`hexagonrpcd` 模式 `-22` 增量 0；`slpi-restart` 模式按 S102-final 口径 `-22` 无风暴（允许单次无害 unassign delta=1，记录原始值；不得出现 ~600 次/秒连续刷屏/CPU 异常占用）；精度：静止合加速度范数接近 9.8 m/s²、噪声在 S102 基线量级（|a|≈9.83±0.012 等）、方向四元数 pitch/roll 与重力倾角一致、加速度/陀螺/方向 200Hz 上限与静止采样率正常；无 tombstone/ANR/崩溃。长期精度与功耗需后续长时间窗口另行累计，本轮只列基线与方法。
- **红线**：本工具不触发 SLPI/hexagonrpcd 重启/停止/启动、不写 `/sys/class/remoteproc`；B10 与 B8 休眠不得同轮交叉；触发失败时按父代理/S96 恢复流程处理，不自动强断电。

### B11 RTC 跨天关机保持与 Enforcing 回归

- **已有证据**：S56 已修 RTC/SDAM offset、禁用 `time_daemon`、`nabu-rtc-sync` 周期回写；重启后与主机时间一致；**关机跨天保持未做**；Enforcing 下 RTC 策略回归依赖 A6（当前 SELinux 运行时仍 Permissive，禁止 `setenforce`）。
- **当前盘点**：`epoch=1798289115`、`rtc_since_epoch=1798289115`（delta 0）；`toybox hwclock -r` 输出 `2026-12-26 12:45:15+0000`（与 UTC 时间一致）；时区 `Asia/Shanghai`；`nabu-rtc-sync` running pid 1218；无 `/sys/class/rtc` 报错。
- **步骤**：`./preflight-readonly.sh --only B11 --out-dir .../b11-before`；用户通过系统电源菜单正常关机（**不是工具/重启命令**），静置数小时/隔夜（至少跨过一个自然日边界更佳；期间不要给设备接电触发自动开机）；次日用户手动开机，等待系统启动稳定；`./preflight-readonly.sh --only B11 --out-dir .../b11-after`；如联网后对比运营商/网络时间；记录关机时刻、开机时刻、epoch/RTC/hwclock/时区、日志中 `nabu-rtc-sync`/RTC 驱动报错；Enforcing 回归待 A6 有 Enforcing 启动基线后单独补，不在本窗口 `setenforce`。
- **记录模板**：
  ```text
  B11 RTC 记录：
  点1（关机前）：UTC____ CST____ epoch____ rtc_since_epoch____ delta____ hwclock -r____（UTC+0000） tz____ nabu-rtc-sync____
  关机方式/时刻：系统电源菜单关机，____
  开机时刻/方式：用户手动开机，____
  点2（开机后）：UTC____ CST____ epoch____ rtc_since_epoch____ delta____ hwclock -r____ tz____ nabu-rtc-sync____
  网络时间同步状态（如联网）：____
  dmesg/logcat RTC 相关异常：有/无（摘要）____
  ```
- **通过判据**：关机跨天/数小时后 RTC 保持当前真实日期时间（与主机/实际时间偏差在正常 RTC 漂移范围，通常秒级至分钟级内；`rtc_since_epoch` 与系统 epoch 差值与关机前同量级），开机后系统时间/日期/时区正确且 `nabu-rtc-sync` 运行、无时间跳回历史时间/1970/8 小时偏移；无 RTC 驱动错误/服务失败；Enforcing 下回归需等 A6 完成后在专门窗口补验并记录，当前 Permissive 不替代 Enforcing 结论。
- **红线**：不写 RTC（不执行 `date -s`、`hwclock -w/--systohc`、`setenforce`）；关机/开机仅由用户手动；如时间错误严重，记录 `hwclock -r`/sysfs 只读值和日志交父代理，不手工校准。

---

## 4. 常见场景与推荐命令映射（速查）

```bash
# 公共基线（全部 B 项）
./preflight-readonly.sh --out-dir /home/qtx/s110-work/scenario-results/pre-all

# A13 / A14 / B1 窗口
./preflight-readonly.sh --only B1 --out-dir /home/qtx/s110-work/scenario-results/b1-before
./observe-window.sh A13-refresh 90 --out-dir /home/qtx/s110-work/scenario-results/a13-obs
./observe-window.sh A14-dt2w 90 --out-dir /home/qtx/s110-work/scenario-results/a14-obs
./observe-window.sh B1-rotation 120 --out-dir /home/qtx/s110-work/scenario-results/b1-obs
./preflight-readonly.sh --only B1 --out-dir /home/qtx/s110-work/scenario-results/b1-after

# A12 拔电（会断 USB ADB，用屏幕/无线 ADB，接回电脑后再做只读 after）
./preflight-readonly.sh --out-dir /home/qtx/s110-work/scenario-results/a12-before
./preflight-readonly.sh --only B7 --out-dir /home/qtx/s110-work/scenario-results/a12-after

# B4 数字小尾巴 / B6 OTG（窗口期间可能断 ADB，结束时接回）
./preflight-readonly.sh --only B4 --out-dir /home/qtx/s110-work/scenario-results/b4-before
./observe-window.sh B4-dac 180 --out-dir /home/qtx/s110-work/scenario-results/b4-dac-obs
./preflight-readonly.sh --only B4 --out-dir /home/qtx/s110-work/scenario-results/b4-after
./preflight-readonly.sh --only B6 --out-dir /home/qtx/s110-work/scenario-results/b6-before
./observe-window.sh B6-otg 180 --out-dir /home/qtx/s110-work/scenario-results/b6-otg-obs
./preflight-readonly.sh --only B6 --out-dir /home/qtx/s110-work/scenario-results/b6-after

# B5 蓝牙耳机
./preflight-readonly.sh --only B5 --out-dir /home/qtx/s110-work/scenario-results/b5-before
./observe-window.sh B5-a2dp 120 --out-dir /home/qtx/s110-work/scenario-results/b5-obs
./preflight-readonly.sh --only B5 --out-dir /home/qtx/s110-work/scenario-results/b5-after

# B3 键盘盖
./preflight-readonly.sh --only B3 --out-dir /home/qtx/s110-work/scenario-results/b3-before
./observe-window.sh B3-keyboard 120 --out-dir /home/qtx/s110-work/scenario-results/b3-obs
./preflight-readonly.sh --only B3 --out-dir /home/qtx/s110-work/scenario-results/b3-after

# B7 真实充电
./preflight-readonly.sh --only B7 --out-dir /home/qtx/s110-work/scenario-results/b7-before
./observe-window.sh B7-charge 300 --out-dir /home/qtx/s110-work/scenario-results/b7-obs
./preflight-readonly.sh --only B7 --out-dir /home/qtx/s110-work/scenario-results/b7-after

# B8 手动休眠/唤醒
./preflight-readonly.sh --only B8 --out-dir /home/qtx/s110-work/scenario-results/b8-before
# 用户手动灭屏休眠/唤醒 1–3 次
./preflight-readonly.sh --only B8 --out-dir /home/qtx/s110-work/scenario-results/b8-after
./analyze-suspend-delta.sh \
  /home/qtx/s110-work/scenario-results/b8-before \
  /home/qtx/s110-work/scenario-results/b8-after

# B10 / B11 只读前后
./preflight-readonly.sh --only B10 --out-dir /home/qtx/s110-work/scenario-results/b10-before
# （父代理在获准独占窗口执行既有 b10-slpi-rediscovery-test.sh；本工具不执行）
./preflight-readonly.sh --only B10 --out-dir /home/qtx/s110-work/scenario-results/b10-after
./preflight-readonly.sh --only B11 --out-dir /home/qtx/s110-work/scenario-results/b11-before
# （用户手动关机隔夜、手动开机）
./preflight-readonly.sh --only B11 --out-dir /home/qtx/s110-work/scenario-results/b11-after
```

- 每次窗口结束：检查对应 `summary.txt` 的 `MISSING/失败项`、`errors.log` 是否为空、`commands.tsv` 是否全部 rc=0；把 `summary.txt` 关键值、`analyze-suspend-delta.sh` 全文、人工确认结论与原始日志路径写入父代理报告。原始大文件仍留在本机 `/home/qtx/s110-work/`，不整包提交 git。
