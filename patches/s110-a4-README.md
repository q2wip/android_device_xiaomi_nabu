# S110 A4 · USB-C 模拟耳机（Audio Adapter Accessory）中间链路与未闭环项

日期：2026-12-26 20:20–20:45 CST（本机档案机 `/home/qtx/nabu-ack73`；远端源码 `q3in`；设备 `2d3c290a` 只读）
范围：集成内核 worktree `s110-a4-kernel` @ base `219da3263`；设备树 worktree `s110-a4-dev` @ base `2ffaa6f`。
本目录是设备树 worktree 内的说明/补丁归档，**不修改共享源码树**（`hardware/interfaces`、`vendor/xiaomi/nabu`、默认 4.14 `device/xiaomi/nabu`/`kernel/xiaomi/nabu` 等）。

## 1. 已落地到 worktree 的独立提交

### 1.1 集成内核（`home/q3in/nabu-ack73/work-s110/wt-a4-kernel`, branch `s110-a4-kernel`）

1. `9efda7dcf` `A4-dt: advertise Type-C Audio Adapter Accessory on PM8150B connector`
   - 文件：`arch/arm64/boot/dts/qcom/sm8150-xiaomi-nabu.dts`
   - 在 `&pm8150b_typec` 的 `connector`（`usb-c-connector`）节点加入标准属性
     `accessory-mode-audio;`（binding：`Documentation/devicetree/bindings/connector/usb-connector.yaml:144-148`）。
   - 作用：`tcpm_fw_get_caps()`（`drivers/usb/typec/tcpm/tcpm.c:8317`）会把
     `TYPEC_ACCESSORY_AUDIO` 放入 `typec_caps.accessory[]`；Rebuild/flash 后
     `/sys/class/typec/port0/supported_accessory_modes` 应从当前的 `none` 变为 `analog_audio`。
   - 不影响普通 USB 主机/设备、PD、显示 DP 路径的既有属性；仅声明 Ra/Ra 音频附件模式能力。

2. `fc3aeb625` `A4-wcd934x: allow DT interim MBHC disable (not analog headset support)`
   - 文件：`sound/soc/codecs/wcd934x.c`、`arch/arm64/boot/dts/qcom/sm8150-xiaomi-nabu.dts`
   - 在 `wcd934x_codec_parse_data()` 解析 `qcom,mbhc-disable`，在 `wcd934x_mbhc_init()` 中
     若置位则打印 `MBHC disabled by DT` 并直接返回，不注册 MBHC 控件/中断；
     `wcd934x_codec_set_jack()` 因 `wcd->mbhc == NULL` 返回 `-ENOTSUPP`，而
     `sm8150_dai_init()` 已明确容忍该返回值，不会使声卡 probe 失败。
   - 等价于 S61 候选 `0002-wcd934x-disable-mbhc-until-usbc-audio.patch` 适配到当前 7.3 树；
     `&wcd9340` 节点加入 `qcom,mbhc-disable;`。
   - **这是防误报 interim，不是模拟耳机支持**：当前没有完整模拟链路，音频 policy 即使收到
     Wired Headset 也无法 `connectExternalDevice`；保留 MBHC 只会在 HPHL/HPHR 浮空时触发
     `wcd934x_mbhc_get_result_params()` ramp error，遗留 0 Ω 被当作有效阻抗并报告 MONO/STEREO
     plug。内置扬声器路径（QUAT_TDM_RX_0 → CS35L41）与内置双麦路径（SLIMBUS_0_TX → WCD934x
     AIF1_CAP）均不依赖 MBHC。未来完成全链路后应删除该 DT 属性并重新启用 MBHC。

### 1.2 设备树（`home/q3in/nabu-ack73/work-s110/wt-a4-dev`, branch `s110-a4-dev`）

本提交只新增 `patches/` 下说明与以下 3 个补丁文件，**不直接改** `audio/audio_policy_configuration.xml`
（另一 A17 代理正在直接编辑该文件与 `audio_policy_volumes.xml`），也不改 `mixer_paths.xml` /
`audio_platform_info.xml`（当前 AIDL ALSA HAL 不读取它们，见 §2.4）。

- `patches/s110-a4-audio-policy.patch`
  - 针对设备树 HEAD（`2ffaa6f`）的 `audio/audio_policy_configuration.xml` 生成，clean HEAD 上
    `git apply --check` 通过。
  - 增加 `Wired Headset Mic`（`AUDIO_DEVICE_IN_WIRED_HEADSET`, source，48 kHz mono/stereo）
    devicePort，并把 `primary input` 的 sources 改为 `Built-In Mic,Wired Headset Mic`。
  - **未写入当前工作树**：需在并发 XML 修改合并后手工应用/合并，且它只是必要项，不足以单独
    让耳机工作（需同时有 AIDL HAL 外部模拟设备连接修复、内核 DAI/路由与 MBHC gating）。
- `patches/s110-a4-aidl-alsa-external.draft.patch`（**草稿，不可直接在设备树应用**）
  - 针对 `hardware/interfaces` 仓库根（`audio/aidl/default/alsa/ModuleAlsa.cpp`）。
  - 当前 AOSP AIDL ALSA HAL 在 `ModuleAlsa::populateConnectedDevicePort()` 调用
    `alsa::getDeviceProfile()`，而 `UtilsAlsa.cpp:348-364` 要求 `AudioDeviceAddress::Tag::alsa`；
    XML→AIDL 转换（`XsdcConversion.cpp:226-241`）只生成 `Tag::id` 或空 address，故
    `Wired Headset` / `Wired Headset Mic` 的 `connectExternalDevice()` 失败（S61 记录为
    `APM failed ... error=1`）。草稿对 `connection == "analog"` 的端口保留 XML 静态 profile
    返回 OK；`StreamPrimary::getCardAndDeviceId()` 对非 `CARD_x_DEV_y` 地址默认打开 card0/dev0。
  - **未应用**：`hardware/interfaces` 是硬性禁止修改的共享树，且需要重建
    `com.android.hardware.audio` APEX 并回归 USB 数字音频；必须单列范围/用户明确授权后再做。
- `patches/s110-a4-dai-draft.patch`（**草稿，相对集成内核源码根，不应用到实时 DT**）
  - 给 `sound` 节点增加 `headphones-dai-link`：
    `q6afedai SLIMBUS_6_RX` + `q6routing` + `<&wcd9340 6>`（WCD934x DAI index 6 =
    `wcd934x_rx4` / `AIF4_PB`，与 stock `mixer_paths.xml` 的 `SLIM RX2/RX3 MUX = AIF4_PB`
    路径一致；详见 §3.2）。
  - 修正 `sound/soc/qcom/sm8150.c` 的单全局 `slim_port_setup` 限制：允许每个 SLIM BE link
    为自己的 codec DAI 设置 channel map/sysclk，同时只调用一次 `set_jack`（新增
    `slim_jack_setup`），否则第二条 SLIM link 可能漏配 channel map，风险波及现有双麦采集。
  - **未启用原因**：无实机音频回放/录音验收条件；且实时新增 BE link 若 probe/路由有误会
    危及 S58/S81 已闭环的内置扬声器与双麦。必须完成 HAL/policy/路由并回归后才可进实时 DT。

## 2. 当前设备只读证据与根因核对（2026-12-26 20:30–20:43 CST）

### 2.1 Type-C / FSA4480（设备只读）

- `/sys/class/typec/port0/`：`port_type=dual`、`data_role=device`、`power_role=sink`、
  `orientation=reverse`、`supported_accessory_modes=none`（当前 DT 无 `accessory-mode-audio` 的直接证据）。
- `/sys/bus/i2c/devices/1-0043/`：`modalias=of:Ntypec-muxT(null)Cfcs,fsa4480`，`driver -> fsa4480`；
  `consumer:typec:port0` devlink、`typec_mux/1-0043-mux`、`typec_mux/1-0043-switch` 均存在；
  `port0` 侧 `supplier:i2c:1-0043`。说明主line `drivers/usb/typec/mux/fsa4480.c` 已 probe，
  `mode-switch`/`orientation-switch`/graph endpoint DT 结构正确，不是“FSA4480 没 probe 成 typec mux”。
- 内核模块/配置：`fsa4480(E)`、`qcom_pmic_tcpm(E)` 已加载；`/proc/config.gz` 有
  `CONFIG_TYPEC_MUX_FSA4480=m`（无需改 defconfig/modules.load）。
- TCPM 源码：`qcom_pmic_typec_port.c` 已识别 `AUDIO_ACCESS_RA_RA` 并返回 `TYPEC_CC_RA`；
  `tcpm.c` 支持 Ra/Ra → `AUDIO_ACC_ATTACHED` → `tcpm_acc_attach()` 中 `state = TYPEC_MODE_AUDIO` →
  `tcpm_mux_set()`/`typec_set_mode()` → FSA4480 `fsa4480_mux_set()` 写 Audio Accessory 寄存器
  （`FSA4480_ENABLE_USB | FSA4480_ENABLE_AGND` + auto jack detect）。当前唯一缺失的 DT 声明是
  `accessory-mode-audio`；本次已加入内核 DT 提交 `9efda7dcf`（刷后待实机确认 sysfs 变为 `analog_audio`）。

### 2.2 WCD934x MBHC（设备只读 + 静态 + 历史）

- 静态：`wcd934x_mbhc_get_result_params()` 在 `c1==0 || x1==0` 时 `goto ramp_down`，不写 `*zdet`，
  调用方局部变量初始 0 最终被 `wcd934x_wcd_mbhc_calc_impedance()` 当成 0 Ω，进而
  `MONO/STEREO plug type detected` 并上报 Android（S58 `S58-final1.log:206-210` 与 S61 证据）。
- 当前 S109 运行时（`tinymix2 -D 0 contents` 只读）：`HPHL/HPHR Impedance = 00`、`HPH Type = 00`、
  `Headset Jack 0Off`；当前 `/home/qtx/diag-s109/boot-.../dmesg-merged.txt` 未见 ramp error，
  `dumpsys audio` 未见本次开机的 `setWiredDeviceConnectionState/APM failed`。因此该误报在当前
  boot 未复现，但源码缺陷路径仍在，S81 之后的 WCD934x DAPM 清理并未修复 MBHC 逻辑；本次
  interim `qcom,mbhc-disable` 从源头跳过 MBHC init，消除该路径且不影响内置扬声器/双麦。

### 2.3 WCD934x DAI / machine driver / 音频路由（静态）

- 主line `sound/soc/codecs/wcd934x.c` 注册 7 个 DAI：`[0] wcd934x_rx1 (AIF1_PB)`、
  `[1] wcd934x_tx1 (AIF1_CAP)`、`[2] wcd934x_rx2 (AIF2_PB)`、`[3] wcd934x_tx2 (AIF2_CAP)`、
  `[4] wcd934x_rx3 (AIF3_PB)`、`[5] wcd934x_tx3 (AIF3_CAP)`、`[6] wcd934x_rx4 (AIF4_PB)`；
  播放 DAI 有完整 `wcd934x_hw_params/trigger/set_channel_map/get_channel_map` 与 DAPM
  `AIF*_PB`/`SLIM RX* MUX`/`RX INT*`/`HPHL/HPHR PA` 路径。
- `q6afe-dai.c` 有 `SLIMBUS_6_RX`（id 14）DAI/控件与 `Slimbus6 Playback` 路由；`q6routing.c` 有
  `SLIMBUS_6_RX Audio Mixer MultiMedia1` 控件；`sm8150.c` 的 `sm8150_slim_snd_hw_params()`/
  `sm8150_dai_init()` 已覆盖 `SLIMBUS_0_RX...SLIMBUS_6_TX`，但当前 DT `sound` 节点只有
  `Speaker Playback`（QUATERNARY_TDM_RX_0）与 `SLIM Capture 1`（SLIMBUS_0_TX，`<&wcd9340 1>`），
  没有耳机回放 BE link。
- **machine driver 约束**：`sm8150_dai_init()` 用单一 `slim_port_setup` 标志，仅首次 SLIM link
  设置 codec channel map；直接加第二条 SLIM link 可能让另一条 DAI 漏配 channel map，甚至影响
  现有 SLIM Capture 双麦。草稿补丁已改为逐 link 设置 channel map、单次 `set_jack`。实时 DT 未启用。
- 4.14 stock `audio/mixer_paths.xml` 的 `headphones` 路径使用
  `SLIM RX2 MUX=AIF4_PB`、`SLIM RX3 MUX=AIF4_PB`、`RX INT1_2 MUX=RX2`、`RX INT2_2 MUX=RX3`
  与 `HPHL/HPHR Volume`；对应 WCD934x DAI 6 / `AIF4_PB`，故草稿采用 `<&wcd9340 6>`。
  该路由在实时 DT 启用前仅作草稿；AIDL HAL 下还需启动脚本设置对应 tinymix 控件
  （主line 控件名与 4.14 不完全相同，需先 `tinymix2 -D 0 contents` 核对，例如
  `SLIMBUS_6_RX Audio Mixer MultiMedia1`、`SLIM RX2 MUX`、`SLIM RX3 MUX`、`RX INT1_2 MUX`、
  `RX INT2_2 MUX`、`HPHL Volume`/`HPHR Volume` 等）。

### 2.4 用户态音频栈（设备只读 + 源码只读）

- 当前 AIDL audio HAL：`/apex/com.android.hardware.audio/bin/hw/android.hardware.audio.service-aidl.example`
  （`vendor.audio-hal-aidl`，实际二进制来自 AOSP `hardware/interfaces/audio/aidl/default`，
  APEX `com.android.hardware.audio`）；maps 含 `libtinyalsav2.so`、`libxml2.so`；
  `dumpsys media.audio_policy` 显示 `Config source: AIDL HAL`。**不是 QTI PAL/AIDL audio HAL**。
- 当前 HAL 读 `/vendor/etc/audio_policy_configuration.xml`（经 `audio_get_audio_policy_config_file()`
  的 XML→AIDL 转换），并通过 `PrimaryMixer`/`StreamPrimary` 使用 card 0 device 0；
  **不读取** `audio/mixer_paths.xml`、`audio/audio_platform_info.xml`、`audio/audio_io_policy.conf`；
  因此本轮未修改这些 QTI 风格配置文件（修改不会生效）。实际启动路由由
  `rootdir/bin/init.nabu.dsp-boot.sh` 中的 `/vendor/bin/tinymix` 命令设置。
- 当前 policy：`dumpsys media.audio_policy` 已声明输出 `Wired Headset`、`Wired Headphones`，
  但 `primary input` 仅支持 `Built-In Mic`，没有 `Wired Headset Mic`。`patches/s110-a4-audio-policy.patch`
  补齐该 devicePort 及 `primary input` 路由；但受 `hardware/interfaces` `Tag::alsa` 限制，
  未应用草稿 HAL 补丁前即使检测到 Wired Headset/Mic，APM `connectExternalDevice` 仍会失败。

## 3. 未闭环项与后续计划

1. **MBHC gating（真实完整方案）**：主line `wcd-mbhc-v2` 已有 `typec_analog_mux`、
   `wcd_mbhc_typec_report_plug/unplug` 基础设施，但 `wcd934x.c` 未接 FSA4480/Type-C mux 状态；
   需要从 typec/TCPM/FSA4480 音频模式通知 WCD934x MBHC（或通过标准 typec mux/notifier 路径），
   并修正 `wcd934x_mbhc_get_result_params()` ramp error 返回 `WCD934X_ZDET_FLOATING_IMPEDANCE`
   或向上传播错误。完成后移除 `qcom,mbhc-disable` 并实机插拔测试。
2. **耳机回放/录音 DAI 与路由**：应用 `patches/s110-a4-dai-draft.patch` 到集成内核并构建验证声卡
   probe（确认 X5 card 仍在、内置扬声器/双麦无回归），再在启动脚本增加 SLIMBUS_6_RX + WCD934x
   AIF4_PB/HPH/耳机麦路径并实机播放/录音。
3. **AIDL HAL**：在获得明确范围许可后，将 `patches/s110-a4-aidl-alsa-external.draft.patch` 应用到
   `hardware/interfaces/audio/aidl/default/alsa/ModuleAlsa.cpp`，重建 `com.android.hardware.audio`
   APEX，回归 USB 数字音频（`USB Headset Out/In` 仍必须走 `ModuleUsb` 动态 profile）。
4. **策略文件**：在并发代理修改落盘后应用 `patches/s110-a4-audio-policy.patch` 到
   `audio/audio_policy_configuration.xml`，重新生成 vendor.img，并验证 `dumpsys media.audio_policy`
   出现 `Wired Headset Mic`；与 HAL draft 一起完成 `APM connectExternalDevice` 成功。
5. **真实硬件**：以上全部完成前，插无源 Type-C 3.5 mm 模拟转接头只应期待 Type-C/FSA4480
   `analog_audio` attach；MBHC 已禁用，Android 不会报 Wired Headset、不会切到耳机、不会出现
   `APM failed`；播放仍走内置扬声器、录音仍走内置麦。最终模拟耳机播放/mic 录音需硬件实测。

## 4. 构建与刷后安全验收（只读为主）

### 4.1 需要构建的分区

- 在完整 crDroid/A17 树用 `tools/build-images.sh`（或
  `m -j4 bootimage vendorbootimage vendorimage odmimage`）重建：
  - `vendor_boot.img`：包含更新后的 `sm8150-xiaomi-nabu-s102.dtb`（`accessory-mode-audio` +
    `qcom,mbhc-disable`）；
  - `vendor.img`：包含重新编译的 `/vendor/lib/modules/snd-soc-wcd934x.ko`（解析 `qcom,mbhc-disable`
    并跳过 MBHC init）；`fsa4480.ko`、`modules.load` 无需改（`CONFIG_TYPEC_MUX_FSA4480=m` 已启用）；
  - `boot-ksu-128.img`：由 `tools/build-images.sh` 按新内核映像重新打包；若构建比较确认 kernel
    Image 哈希变化/构建流水线要求配套，应与 `vendor_boot`/`vendor` 一同刷；`odm.img` 预期不变。
- 刷前仍按 AGENTS 规则只读门禁 + 新建 7 分区备份并在备份目录内 `sha256sum -c`；只刷 slot A 的
  目标分区，禁止触碰 persist/modemst/fsg/GPT。

### 4.2 刷后只读验收命令（不插转接头）

```sh
adb -s 2d3c290a shell 'cat /sys/class/typec/port0/supported_accessory_modes'   # 期望 analog_audio
adb -s 2d3c290a shell 'su -c "dmesg | grep -i -E \"MBHC disabled by DT|Impedance detect ramp error|MONO plug|plug type detected\""'  # 期望仅 MBHC disabled by DT
adb -s 2d3c290a shell 'su -c "logcat -b kernel -d | grep -i -E \"mbhc|impedance|mono plug\""'
adb -s 2d3c290a shell 'su -c "dumpsys audio | grep -i -E \"setWiredDeviceConnectionState|APM failed|Wired Headset\""'  # 期望无 wired 插入/APM failed
adb -s 2d3c290a shell 'su -c "/system/bin/tinymix2 -D 0 contents | grep -i -E \"HPHL Impedance|HPHR Impedance|HPH Type|Headset Jack\""' # MBHC 禁用后应无这些 MBHC 控件
adb -s 2d3c290a shell 'dumpsys media.audio_policy | grep -E "Config source|Speaker|Wired Headset|Built-In Mic"'
```

- **内置扬声器/双麦回归**：由用户用日常播放器播放视频/音乐并录音（只读侧看
  `dumpsys media.audio_policy` 默认输出仍为 Speaker，`/proc/asound/cards` 仍为 `X5`，
  `su -c "lsmod | grep -E \"wcd934x|fsa4480|sm8150\""` 模块正常；不播放/不写 sysfs 是测量约束，
  验收时由用户操作）。
- **USB 数字 USB DAC/耳机回归**：插数字 USB-C DAC，只读检查
  `dumpsys media.audio_policy` 仍列出并可选 `USB Headset Out/In`，`dumpsys usb` 与
  `dumpsys audio` 无 APM failed；播放/录音由用户实测。旧 `fsa4480`/TCPM 行为不应受影响
  （仅新增 caps 与 `qcom,mbhc-disable`）。

### 4.3 插入无源 3.5 mm Type-C 模拟转接头后（用户实测，只读）

```sh
adb -s 2d3c290a shell 'cat /sys/class/typec/port0-partner/accessory_mode'   # 期望 analog_audio（Type-C attach 成功）
adb -s 2d3c290a shell 'cat /sys/class/typec/port0/supported_accessory_modes' # analog_audio
adb -s 2d3c290a shell 'su -c "dmesg | grep -i -E \"tcpm|fsa4480|typec|audio\""'
adb -s 2d3c290a shell 'su -c "dumpsys audio | grep -i -E \"setWiredDeviceConnectionState|APM failed|Wired Headset|Selected Device\""'
adb -s 2d3c290a shell 'dumpsys media.audio_policy | grep -E "Wired Headset|Wired Headphones|Wired Headset Mic|primary input"'
adb -s 2d3c290a shell 'dumpsys media.audio_flinger | grep -i -E "output|device|headset|speaker"'
```

- **当前提交后的预期（诚实界定）**：`accessory_mode` 应变为 `analog_audio`，说明 PMIC TCPM 识别
  Ra/Ra 且 FSA4480 已收到音频模式；由于 MBHC interim 禁用且 HAL/DAI/policy 未全闭环，
  `dumpsys audio` **不会**出现 Wired Headset 插入、播放入耳仍走 Speaker/数字 USB、录音仍走
  Built-In Mic，且不应出现 `APM failed`。若出现 Wired Headset 误报或 `APM failed` 属缺陷回退。
- 在后续应用 HAL/policy/DAI 草稿并实机验收后，再按上述同组只读命令确认：`dumpsys audio`
  出现 `setWiredDeviceConnectionState(... WIRED_HEADSET ...)` 且无 `APM failed`，
  `dumpsys media.audio_policy` 选中 `Wired Headset`（输出）与 `Wired Headset Mic`（输入），
  `dumpsys media.audio_flinger` 显示对应路由，播放/录音由用户回环验证。
