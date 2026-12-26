# S110 · A21 开机初期低优先级残留/假阳性逐项归类

- 日期：2026-12-26
- 设备：`2d3c290a`，slot A，S108/S109 镜像（内核 `7.3.2-4k-g219da3263dac #14`，SELinux Permissive）
- 日志来源级别：设备只读 / 内核级（dmesg 与 logcat kernel/system 缓冲）+ Android 运行时（logcat/dumpsys/`service list`/`pm`）+ 源码静态（远端 `crd-a17` 与集成内核只读）
- 原始快照：本机 `/home/qtx/diag-s109/boot-20261226-185139/`（27 个 `logcat-*.txt`、32+ 个 `dmesg-u*.txt`）；归档 `reports/bringup/runtime/S7/S109-bootlog/raw/`
- 计数口径：对本机 27 个 `logcat-*.txt` 按 `(时间戳,pid,tid,级别,消息)` 去重后统计；同一内核 printk 在 dmesg/logcat 缓冲重复出现时以 dmesg 实际行数为准并在条目内注明
- 源码基线：设备树 `s110-a21-bootmisc` 基于 `2ffaa6f`；本任务只修改了 `rootdir/etc/init.qcom.rc` 的 5 个不存在二进制的可选 service 段（commit `605a1acc2478ff29d16f746a82c9cfd1b8423490`）并新增本归类文档；未改任何 sepolicy、上游/共享树、vendor 或内核文件

## 汇总表

| # | 日志项 | 去重计数 | 归类 | 本轮动作 |
|---|---|---|---:|---|
| 1 | `Bluetooth: hci0: Frame reassembly failed (-84)` | 实际内核 1 次（logcat 2 缓冲副本） | 正常回退 / 驱动固件初始化瞬态 | 不改 |
| 2 | `irsc_util: irsc_feed_config: Security config ioctl failed` | 1 | 外部组件固有限制（vendor 二进制 + 内核接口差异，退出 0） | 不改 |
| 3 | `gpuservice: Failed to open feature config file: /system/etc/angle/feature_config_vk.binarypb` | 1 | 正常回退 / 可选探测（源码缺文件即空覆盖默认） | 不改 |
| 4 | SF `getOverlaySupport`/`getDisplayIdentificationData`/`getPerFrameMetadataKeys` `Status(-8)` + `drmhwc Failed to get display bounds d=0` | 4（各 1） | 正常回退 / 可选能力不支持 + 启动早期探测一次 | 不改（共享树只读） |
| 5 | `fingerprint` service not found / `SystemServiceRegistry: Manager wrapper not available: fingerprint` | 4 次 wrapper 失败 | 无指纹硬件设备的正常框架行为（非设备树缺陷） | 不改 |
| 6 | `neuralnetworks@1.3-service: cannot load function CreateAccelerator for unnhal-acc-adreno.so` | 1 | 外部组件固有限制（vendor 预构建服务/库 ABI 不匹配；不影响 qti-hta A11） | 不改（不 disable 同进程服务） |
| 7 | init 缺失可选二进制 `ptt_socket_app`/`nqnfcinfo`/`loc_launcher`/`mlid`（+ disabled `ptt_ffbm`） | 4 次启动失败（ptt_ffbm 未启动） | **设备树安全可修（已修并 commit）** | 移除 5 个 service 定义 |
| 8a | `SystemServiceRegistry` 早期 `supervision`/`usb` wrapper 未发布 | 各 1 | 正常启动时序瞬态（后续均已发布） | 不改 |
| 8b | `update_engine prefs_->GetInt64(kPrefsPreviousSlot)` | 1 | 首次启动/无 OTA 标记的默认分支（一次性） | 不改 |
| 8c | `KernelSU selinux_hide fake status is not initialized after post-fs-data` | 4 条相关日志（1 次状态警告） | 外部组件内部状态（Permissive 下 KernelSU 特性未启用） | 不改 |
| 8d | 假阳性：`CHIUSECASE [ERROR] EnumerateCameras`、`ln8000_interrupt_handler`、`NativeTombstoneManager` 40 条 | 15 / 2 / 40 | 历史扫描/调试日志/厂商日志级别误用，非故障 | 不改 |
| 9 | `RkpdWidevine: ... Failed to get property: ERROR_DRM_CANNOT_HANDLE` | 1 次任务（20 行 RkpdWidevine 输出） | 外部组件限制（原厂 Widevine 16 L3 插件无 `provisioningModel` 属性；Worker 捕获后 SUCCESS）；与 H1 同场但非同源 | 不改 |

---

## 1. `Bluetooth: hci0: Frame reassembly failed (-84)`

- 去重计数：dmesg 实际 **1 次**：`[19.185733] [T13] Bluetooth: hci0: Frame reassembly failed (-84)`（`raw/dmesg-merged.txt:2499`，32 个 dmesg 快照均只含此行）。logcat 看到同一消息的两份缓冲副本：system 缓冲 `18:51:56.499 pid76`、radio 缓冲 `18:52:10.376 pid13`；dmesg 无第二次 printk，S109 报告 ×1 与之相符。
- 原始上下文（内核级）：`19.164664 setting up wcn399x` → `19.185733 Frame reassembly failed (-84)` → `19.288656 QCA Product ID :0x0000000a` → `19.296547 Downloading qca/crbtfw32.tlv` → `19.788778 Downloading qca/crnv32.bin` → `20.087610 QCA FW build version BTFM.CHE.3.2.0.c2-00044-QCACHROMZ-1` → `20.087620 QCA setup on UART is completed`。运行时（Android）：`dumpsys bluetooth_manager` 显示 `State: ON`、`vendor.bluetooth-default` running、配对记录 `LILY PODS` 仍在；无后续 `hci0` 错误。
- 源码根因位置（内核级）：集成内核 `drivers/bluetooth/hci_h4.c:193/216/251` 在 H4 包类型/长度异常时返回 `ERR_PTR(-EILSEQ)`（`-84`）；`drivers/bluetooth/hci_qca.c:1291` `qca_recv()` 记录 `Frame reassembly failed (%d)` 并把 `qca->rx_skb=NULL` 后继续；`hci_qca.c:1911+` 的 `qca_setup()` 在 WCN399x 上电/量速/固件下载阶段会继续重试并成功完成下载。即启动量速/初始 UART 阶段一次坏帧被丢弃后重组恢复。
- 影响判断：**无已证实功能影响**；控制器固件下载成功、hci0 在线、蓝牙打开且保留原有配对。属驱动/固件初始化时序瞬态，不是设备树配置错误；按任务约束不为一行日志改内核驱动。
- 结论：`正常回退或可选探测`（驱动侧自恢复瞬态）。

## 2. `irsc_util: irsc_feed_config: Security config ioctl failed`

- 去重计数：**1**：`18:52:00.622 1181 irsc_util E irsc_feed_config: Security config ioctl failed`。完整生命周期：`18:52:00.615 Starting irsc tool` → `622 Num of entries:298` → `622 Security config ioctl failed` → `622 Ending irsc tool` → `18:52:00.684 Service 'irsc_util' (pid 1181) exited with status 0 oneshot service took 0.062000 seconds`。
- 来源/配置位置：服务由设备树 `rootdir/etc/init.qcom.rc:502` 定义 `service irsc_util /vendor/bin/irsc_util "/vendor/etc/sec_config"`（`class core`, `user root`, `oneshot`，未 `disabled`，故随 class core 启动）。设备上 `/vendor/bin/irsc_util` 存在（11728 B，`proprietary-files.txt:713`），`/vendor/etc/sec_config` 存在（13925 B、333 行 QMI/IPC client group 规则）；`/dev/irsc*` 不存在，`/proc/devices` 无 irsc 设备。sepolicy `device/xiaomi/nabu_ack73/display/sepolicy-qcom-common/irsc_util.te` 只放行 `self:socket ioctl msm_sock_ipc_ioctls`，说明它通过 legacy QCOM IPC socket ioctl 下发安全规则，而不是读写 `/dev/irsc`。
- 源码/内核证据：`strings /vendor/bin/irsc_util`（构建机只读）含 `socket`、`ioctl`、`Absent/Invalid config,Default rules apply`、`%s: Security config ioctl failed`。7.3 集成内核只有上游 `net/qrtr/`（`af_qrtr.c`/`ns.c` 等），`grep IPC_ROUTER_IOCTL|msm_sock_ipc|msm_ipc_router` 在 `net/ drivers/ include/` 无匹配；4.14 参考内核同样无 legacy `msm_ipc_router` 安全配置 ioctl 实现。即原厂工具调用的 legacy QMI/IPC 路由安全规则接口在 mainline/当前 qrtr 栈不存在。
- 影响判断：工具打印一次 E 后正常退出 0；`sec_config` 规则未进入 legacy IPC 路由安全表，二进制自带 "Absent/Invalid config,Default rules apply" 语义为默认规则；未发现任何 Android 功能（Wi‑Fi/蓝牙/传感器/相机/NPU）因此失败。这属于 vendor 预构建二进制与内核 IPC 栈差异，不是设备树 service 行写错；不为了消日志删除服务定义或掩盖安全规则缺口。
- 结论：`外部组件固有限制（vendor 二进制内部 ioctl 失败且无害）`。

## 3. `gpuservice` ANGLE feature config 缺失

- 去重计数：**1**：`18:52:00.711 1190 1190 E gpuservice: Failed to open feature config file: `/system/etc/angle/feature_config_vk.binarypb`.`
- 源码位置（静态，共享树只读）：`frameworks/native/services/gpuservice/GpuService.cpp:60` 固定 `kConfigFilePath = "/system/etc/angle/feature_config_vk.binarypb"`，构造函数交给 `FeatureOverrideParser`；`frameworks/native/services/gpuservice/feature_override/FeatureOverrideParser.cpp:86-93` `readFeatureConfigProtos()` 打开失败仅 `ALOGE` 并返回默认空 `overridesProtos`；`:130-142` 在 `global_features`/`package_features` 均为空时直接 return，保留空的 `mFeatureOverrides`（无任何覆盖，全部沿用 ANGLE/图形默认值）。
- 设备只读证据：`/system/etc/angle`、`/vendor/etc/angle`、`/system_ext/etc/angle` 均不存在；`pm list packages | grep -i angle` 无 ANGLE 包；`getprop ro.hardware.egl=mesa`、`ro.hardware.vulkan=freedreno`、`persist.graphics.egl` 未设置。设备不使用 ANGLE GLES 驱动，该覆盖文件本身为可选调优输入。
- 影响判断：**无功能影响**；缺文件走源码默认空覆盖回退。任务明确不编造非官方 feature 参数；也不应为本条新增空 protobuf 文件/新模块（无 ANGLE 消费者且会无意义改动 system 分区）。
- 结论：`正常回退或可选探测`（AOSP GpuService 可选 override 文件缺失）。

## 4. SurfaceFlinger `Status(-8)` 与 `drmhwc Failed to get display bounds d=0`

- 去重计数：**4** 条（各 1 次）：
  - `18:52:00.883 1194 SurfaceFlinger E getOverlaySupport failed Status(-8, EX_SERVICE_SPECIFIC): '8: '`
  - `18:52:01.340 1194 SurfaceFlinger E getDisplayIdentificationData failed Status(-8, EX_SERVICE_SPECIFIC): '8: '`
  - `18:52:01.341 1173 drmhwc E Failed to get display bounds for d=0`
  - `18:52:01.342 1194 SurfaceFlinger E getPerFrameMetadataKeys failed Status(-8, EX_SERVICE_SPECIFIC): '8: '`
- 源码位置（静态，共享树只读）：
  - `frameworks/native/libs/binder/include/binder/Status.h:67`：`EX_SERVICE_SPECIFIC = -8`；`hardware/interfaces/graphics/composer/aidl/android/hardware/graphics/composer3/IComposerClient.aidl:93`：`EX_UNSUPPORTED = 8`。因此 `Status(-8, EX_SERVICE_SPECIFIC): '8: '` 即 HWC HAL 返回 `EX_UNSUPPORTED`，不是 Binder 崩溃或权限错误。
  - `external/drm_hwcomposer/hwc3/ComposerClient.cpp:1153-1158` `getPerFrameMetadataKeys()` 固定返回 `kUnsupported`；`:1562-1565` `getOverlaySupport()` 固定返回 `kUnsupported`；`:1026-1043` `getDisplayIdentificationData()` 在 `id->data`（`HwcDisplay::GetRawEdid()`，`HwcDisplay.cpp:484-496` 无 EDID blob 时为空）为空时返回 `kUnsupported`。SF `AidlComposerHal.cpp:687-695/1260-1268/1299-1320` 记录 E 并按返回值走既有回退（`Switching to legacy multi-display mode`、无 overlay/metadata keys）。
  - `external/drm_hwcomposer/hwc/HwcDisplay.cpp:337-350` `GetDisplayBoundsMm()`：EDID bounds 不可用时打印 `Failed to get display bounds for d=%d` 并返回安全回退 `{configs_.mm_width, -1}`。`d=0` 是 drm_hwc 固定主显示 handle（`drm/DrmHwc.cpp:84/119` `kPrimaryDisplay = 0`），不是无效/虚拟显示 ID；该调用发生在启动连接阶段（`18:52:01.341 Connecting display 0(HAL ID 0)`）EDID/模式尚未就绪时一次。
- 后续正常证据（Android 运行时只读）：`dumpsys SurfaceFlinger --display-id` 为 `Display 0 (HWC display 0): no display identification data`（无 EDID 识别数据属该 HWC 常态）；`dumpsys SurfaceFlinger` 显示内置显示 `activeMode={resolution=1600x2560, vsyncRate=120.00 Hz, dpi=274.59x274.59}`；`dumpsys display` 物理屏 1600×2560，S107 已实测 60Hz 1600×2560 PNG 截屏。启动后无重复日志。
- 影响判断：**无显示功能影响**；三个查询是 HWC3 可选能力，drm_hwcomposer 明确返回 `EX_UNSUPPORTED`，SF 回退；`d=0` bounds 是启动早期一次安全回退。修复需改上游 `external/drm_hwcomposer` 或 Composer3 能力声明，属只读共享树，不做。
- 结论：`正常回退或可选探测`（HWC3 可选接口不支持 + 启动早期一次探测）。

## 5. `fingerprint` service not found（重点核查）

- 去重计数：S109 全部 27 个 logcat 快照中**没有**字面 `service check fingerprint: not found` 行；实际对应日志为 `SystemServiceRegistry: Manager wrapper not available: fingerprint` **4 次**（18:52:08.897 / 08.903 / 09.115 / 13.939，均来自 `system_server` pid 1442）及对应 `am_wtf` `No service published for: fingerprint`。`service list`（只读）确认：有 `auth: [android.hardware.biometrics.IAuthService]`、`biometric: [android.hardware.biometrics.IBiometricService]`，**无 `fingerprint` 服务**。
- 源码位置（静态）：`frameworks/base/services/java/com/android/server/SystemServer.java:2835-2856` 只有在 `mPackageManager.hasSystemFeature(PackageManager.FEATURE_FINGERPRINT)` 为真时才 `startService(FingerprintService.class)`；当前设备特性列表无该 feature，所以本就不启动、不注册 `fingerprint` 服务。`frameworks/base/core/java/android/app/SystemServiceRegistry.java:1178-1190` 无条件注册 `FingerprintManager` 的 `CachedServiceFetcher`，`:2753-2810` 在 `createService()` 抛 `ServiceNotFoundException` 时走 `onServiceNotFound(e)`，`:2324-2382` 对未被特殊豁免的服务名打印 `Slog.wtf("Manager wrapper not available: ...")`——fingerprint 不在豁免 switch 中，故其他系统组件早期查询 `FingerprintManager` 就会留下这些无害 wtf 日志。
- 硬件与设备树/厂商树证据（全部只读）：
  - `pm list features | grep -i finger`：无任何 `android.hardware.fingerprint` 特性；只有 `android.hardware.biometrics.face`。
  - `/proc/device-tree` 顶层无 fingerprint/fpc/goodix 节点；内核 `arch/arm64/boot/dts/qcom/sm8150*` 无 fingerprint/goodix/fpc/fp-int；`/proc/bus/input/devices` 只有 gpio-keys、pm8941_pwrkey、pm8941_resin、Xiaomi Pad 5 Headset Jack、NVTCapacitiveTouchScreen、NVTCapacitivePen，无指纹输入设备；没有 `/dev/goodix*`、`/dev/fpc*` 等（`ls /dev` 无匹配）。
  - `/vendor`、`/odm` 有界 `find` 仅见 `/vendor/etc/camera/LDC_FPC_TUNING_DATA.bin`（相机 LDC 调参文件，与指纹无关）；`/vendor/bin`、`/vendor/bin/hw` 无指纹 HAL；`/vendor/etc/init`、`/vendor/etc/init/hw` 无 fingerprint `.rc`；设备树/`vendor/xiaomi/nabu` 中无 fingerprint HAL/feature XML/二进制，`device.mk` 也未安装 `android.hardware.fingerprint.xml`；只有通用 QCOM `sepolicy/vendor/hal_fingerprint_default.te` 等模板策略（无对应服务，保持不动，属 A6 范围）。
  - `com.android.hardware.biometrics.fingerprint.virtual` APEX/包是 system_ext 通用预装虚拟测试模块，不是硬件或 fingerprint feature 声明。
- 结论：**nabu（Xiaomi Pad 5）无指纹传感器硬件，特征 XML/HAL 缺失是正确配置，不是漏配置**；`SystemServer` 条件启动 + `SystemServiceRegistry` 未豁免 fingerprint 导致 4 条 wtf 噪声，无功能影响。没有需要清理的设备树残留 fingerprint service/feature；不要为了消日志伪造 `android.hardware.fingerprint.xml` 或 HAL。
- 归类：`正常框架行为（无硬件设备）` / 非设备树缺陷，不改。

## 6. `neuralnetworks@1.3-service: cannot load function CreateAccelerator for unnhal-acc-adreno.so`

- 去重计数：**1**：`18:52:00.607 1157 1157 E android.hardware.neuralnetworks@1.3-service: cannot load function CreateAccelerator for unnhal-acc-adreno.so`。
- 进程/服务来源（运行时 + 静态）：同一进程 pid 1157 由 `/vendor/etc/init/android.hardware.neuralnetworks@1.3-service-qti.rc` 启动（`class hal`，binary 为 vendor 预构建 `vendor/xiaomi/nabu/proprietary/vendor/bin/hw/android.hardware.neuralnetworks@1.3-service-qti`，2,525,720 B），日志 `nnhal main 1.3-09.01:build_lito`、FastRPC 初始化完成；随后在 `18:52:00.673–00.677` 注册了同一进程的 4 个 HIDL 设备：`@1.3::IDevice/qti-default`、`qti-gpu`、`qti-dsp`、`qti-hta`（与 VINTF `android.hardware.neuralnetworks@1.3-service-qti.xml` 声明 `qti-default/qti-dsp/qti-gpu` 和 `...-qti-hta.xml` 声明 `qti-hta` 一致）。
- 预构建库符号证据（构建机只读 `readelf -Ws`）：`unnhal-acc-adreno.so` 只导出 `CreateAccelerator_adreno`；`unnhal-acc-common.so` 导出 `CreateAccelerator_common`/`CreateAccelerator_common_v2`；`unnhal-acc-hta.so` 导出 `CreateAccelerator_hta_v2`；`unnhal-acc-hvx.so` 导出 `CreateAccelerator_hvx_v2`。服务日志显示其对 `unnhal-acc-adreno.so` 查找/缺失的是 `CreateAccelerator`（符号名与库实际导出不一致；服务 binary 是闭源 Qualcomm `vendor/qcom/proprietary/ml/nnhal/unifiedhal/...` 预构建，树内无源码，字符串含 `unnhal-acc-`/`CreateAccelerator_`/`qti-hta`）。设备上该库的 NEEDED 依赖（`libprotobuf-cpp-full-3.9.1.so` 等）存在于 `/vendor/lib64`，未见 linker 报缺库。根因属 vendor 预构建 service 与 Adreno accelerator 库 ABI/加载名不匹配，仅影响 Adreno 库加载。
- 对 A11 / qti-hta 的影响（实机既有证据，S107 `raw/verify-a11-nnapi.log`）：NNAPI 运行时枚举 5 个设备：`qti-default`、`qti-dsp`、`qti-gpu`、`qti-hta`、`nnapi-reference`；`qti-hta` `getSupportedOps rc=0 supported=1`、compile 25.64 ms、compute **1.00 ms**、对比参考 `exact=230/256 max_abs_diff=1`、NPU `ipc_irq` 0→10；`qti-default` compute 1.97 ms；`qti-dsp`/`qti-gpu` 当前 `supported=0`。即 **A11 的 NPU 路径走同一进程的 `qti-hta`，正常通过，未被此错误影响**；失败仅使 `unnhal-acc-adreno.so` 不可用（GPU NN 加速器）。
- 处置约束：不能停用/禁用整个 `neuralnetworks_hal_service`（会一起丢掉 `qti-hta`/`qti-default`/`qti-dsp`）；设备树无 accelerator 列表配置项可改；vendor 预构建库/服务与 `vendor/xiaomi/nabu` 只读，不在本轮范围。无需 sepolicy 改动。
- 结论：`外部组件固有限制（vendor 预构建 ABI 不匹配；不影响 A11 qti-hta/AIDL NPU）`，不改；如未来要恢复 Adreno HIDL 1.3 加速器，需替换匹配的 vendor 服务/库并单独验收。

## 7. init 缺失可选二进制（本次唯一设备树修复）

- 去重计数：S109 启动出现 **4** 条 `Could not start service`（另 `ptt_ffbm` 为 `disabled` 未启动、无报错，但引用同一缺失二进制）：
  - `18:52:01.031 E init: Could not start service 'ptt_socket_app' as part of class 'main': Cannot find '/system/vendor/bin/ptt_socket_app'`
  - `18:52:01.031 E init: Could not start service 'vendor.energy-awareness' as part of class 'main': Cannot find '/vendor/bin/energy-awareness'`（属 **A16** 范围，本轮未动）
  - `18:52:01.133 E init: Could not start service 'nqnfcinfo' as part of class 'late_start': Cannot find '/system/vendor/bin/nqnfcinfo'`
  - `18:52:01.133 E init: Could not start service 'mlid' as part of class 'late_start': Cannot find '/vendor/bin/mlid'`
  - `18:52:01.134 E init: Could not start service 'loc_launcher' as part of class 'late_start': Cannot find '/system/vendor/bin/loc_launcher'`
- 现状核对（设备只读 + 主机树只读）：`/vendor/bin/nqnfcinfo`、`/vendor/bin/ptt_socket_app`、`/vendor/bin/loc_launcher`、`/vendor/bin/mlid`、`/vendor/bin/energy-awareness` 全部不存在；`/dev/socket/mlid` 不存在；`find /vendor /odm` 无这些二进制；主机 `vendor/xiaomi/nabu`/设备树无对应源码或预构建；`/vendor/etc/init` 与 `/vendor/etc/init/hw` 下无这些服务的原生/重复 `.rc`。服务定义只在设备树 `rootdir/etc/init.qcom.rc`：`nqnfcinfo`(378)、`ptt_socket_app`(543)、`ptt_ffbm`(550)、`mlid`(588-592)、`loc_launcher`(594)；在设备树、`vendor/xiaomi/nabu`、`system/core/rootdir`、`hardware/qcom/opensource`、`packages/modules/Bluetooth` 全树搜索均**无 `start <name>` 触发器**（仅 `drmdiag` 等其他服务有 trigger）。`/system/vendor` 是 `/vendor` 的正常 symlink 路径（`/system/vendor/bin/...` 与 `/vendor/bin/...` 同一目标），不是路径拼写问题，而是二进制确实未打包。
- 根因：`init.qcom.rc` 从 QCOM 通用模板继承了 PTT 对讲（`ptt_socket_app`/`ptt_ffbm`）、NFC 信息工具（`nqnfcinfo`）、QTI 定位 launcher（`loc_launcher`）、小米位置守护（`mlid`）的 service 段，但 nabu 的 `proprietary-files.txt`/vendor 镜像并未携带这些可选二进制；除 `ptt_ffbm` 外均未 `disabled`，init 在 class 启动时逐个报找不到可执行文件。删除 service 定义不会产生新的 `start ... not found`（全树无触发器），也不会移除任何现存功能（二进制和相关位置/对讲/NFC 工具本就不存在）。
- 本轮修复（commit `605a1acc2478ff29d16f746a82c9cfd1b8423490`）：在 `rootdir/etc/init.qcom.rc` 删除 `nqnfcinfo`、`ptt_socket_app`、`ptt_ffbm`、`mlid`、`loc_launcher` 五个 service 块（共 30 行；`mlid` 与 `ptt_ffbm` 按同一确认缺失证据一并清理）。`vendor.energy-awareness` 属 A16 未碰；`irsc_util` 服务保留（见第 2 项）。`config.fs` 中 `loc_launcher` 条目仅用于不存在的文件，无害且不在本轮编辑边界，未改。
- 验证：设备树 diff 检查无语法破坏（只删完整 service 块）；无触发器引用；无 sepolicy 新规则需求（原 `vendor_location_exec` 等仅闲置）。需构建并刷 `vendor.img`（`rootdir/Android.bp` 将 `init.qcom.rc` 装到 `/vendor/etc/init/hw/init.qcom.rc`），刷后日志应不再出现上述 4 条（`vendor.energy-awareness` 仍由 A16 处理），且无新增 `service ... not found` 命令错误（本轮未刷机/重启，待父代理合入后验证）。
- 结论：`设备树安全可修（本次已修并 commit 605a1acc...）`。

## 8. 其他低优先级项逐项归类

### 8a. `SystemServiceRegistry` 早期 `supervision`/`usb` 未发布

- 计数：`Manager wrapper not available: supervision` 1 次（`18:52:08.127`，对应 `am_wtf No service published for: supervision`）；`Manager wrapper not available: usb` 1 次（`18:52:08.858`）。
- 源码/时序（静态 + 运行时）：`SystemServer.java:1734-1742` 启动 `SupervisionService.Lifecycle`、`:2588-2596` 条件 `FEATURE_USB_HOST/USB_ACCESSORY` 启动 `UsbService.Lifecycle`（设备有 `android.hardware.usb.host/accessory.xml`）。`SystemServiceRegistry.CachedServiceFetcher.getService()`（`SystemServiceRegistry.java:2753-2812`）捕获 `ServiceNotFoundException` 后回到 `getSystemService` 打印 wrapper wtf；日志随后 `18:52:08.208 Starting com.android.server.supervision.SupervisionService$Lifecycle`，DeviceSettings/UsbPortManager 启动。当前 `service list` 已含 `254 supervision: [android.app.supervision.ISupervisionManager]`、`283 usb: [android.hardware.usb.IUsbManager]`。
- 影响：启动早期系统组件在服务发布前查询 manager 的瞬态；后续服务正常注册、USB HAL running，无功能影响。归类：`正常启动时序瞬态（后续已 found）`，不改。

### 8b. `update_engine prefs_->GetInt64(kPrefsPreviousSlot)` 失败

- 计数：**1**：`18:52:01.320 1322 update_engine E [ERROR:update_attempter_android.cc(1156)] prefs_->GetInt64(kPrefsPreviousSlot, &previous_slot) failed.`
- 源码（静态）：`system/update_engine/aosp/update_attempter_android.cc:1150-1170` `OTARebootSucceeded()` 用 `TEST_AND_RETURN_FALSE(prefs_->GetInt64(kPrefsPreviousSlot,...))`，首启/无 OTA 标记时 pref 不存在即返回 false；`Init()`（`:235-260`）随后打印 `OTAResult::NOT_ATTEMPTED`（日志 `18:52:01.322`）并正常 `SetStatusAndNotify(IDLE)`、调度 `CleanupPreviousUpdateAction`；`ClearUpdateCompletedMarker()`（`:1048-1052`）会删除 `kPrefsPreviousSlot`，故无上次更新标记时本就会缺失。后续日志 `18:52:13.481 ActionProcessor: finished last action CleanupPreviousUpdateAction with code ErrorCode::kSuccess`，无 boot 失败。
- 影响：首次启动/非 OTA 启动的默认分支日志级别偏高，不影响 A/B 启动与更新引擎运行。归类：`首次启动一次性 / 默认分支正常`，不改。

### 8c. `KernelSU selinux_hide` 初始化提示

- 计数：4 条相关日志：`18:51:52.956 registered handler for selinux_hide`；`18:51:53.924 initialize_fake_status: skip not enforcing` + `fake status need late initialization`；`18:51:59.331 E KernelSU: selinux_hide: fake status is not initialized after post-fs-data!`（pid 1102 `ksud post-fs-data`，同段 `Feature config not found, using defaults`、`SELinux permissive or disabled, apply rules!`）；`18:52:13.373 I KernelSU: selinux_hide is not enabled - drop backup_sepolicy`（pid 2595 `ksud boot-completed`）。
- 源码（静态，归档 KernelSU 源码只读）：`device/xiaomi/nabu_ack73/prebuilt/kernelsu/KernelSU-v3.3.2/kernel/feature/selinux_hide.c:680-705` 在 `initialize_fake_status()` 跳过非 Enforcing 状态时 `pr_warn("fake status need late initialization")`，post-fs-data 阶段 `fake_status` 仍为空则 `pr_err("... not initialized after post-fs-data!")`；`:755-762` 特性未启用时 `pr_info("selinux_hide is not enabled - drop backup_sepolicy")`。设备当前 SELinux Permissive；`ksud` post-fs-data 与 boot-completed 均 exit status 0；`KernelSU su -c` 只读命令可用。
- 影响：KernelSU 为 Enforcing 隐藏伪造 SELinux 状态的内部特性在当前 Permissive/默认特性配置下不启用，属组件内部状态提示，不是 Android 功能故障；不比 `收/改 KernelSU`（归档源码/预构建，范围外）。归类：`外部组件内部状态（非 Android 故障）`，不改。

### 8d. 假阳性项目

- `CHIUSECASE [ERROR] EnumerateCameras`：去重 **15** 条 `EnumerateCameras` 相关行（其中 3 条 `[ERROR]` 内容为 `Camera Count: m_numExposedLogicalCameras = 4, m_numLogicalCameras = 4 Physical camera = 2`、`Internal camera ID = 0..3 ... isExposed:1`；另有 `[INFO] CameraID Published ID = 0..3`）。这是厂商 CHI/CAMX 扩展模块把正常枚举信息用 `[ERROR ]` 级别输出；4 个逻辑 camera 发布，S102 A1 预览/切换/实拍已通过。非故障；不改。
- `ln8000_interrupt_handler`：去重 **2** 条（同一中断：`18:51:55.962 E ln8000@pri: ln8000_interrupt_handler: ln8000_interrupt_handler enter!`、`55.966 I ... int_reg=0x0, int_msk=0x7f, masked_int=0x0`）。内核源码 `drivers/power/supply/ln8000_charger.c:1308` 使用 `ln_err()`（pr_err 级）打印 IRQ 入口调试，随后 `ln_info` 打印寄存器；当前一次正常寄存器值；S107 A12 电量/充电正常。属驱动调试日志，非故障；不改内核驱动。
- `NativeTombstoneManager` 40 条：去重 **40** 条 `E NativeTombstoneManager: Tombstone's UID (...) not an app, ignoring`（`18:52:09.332–09.892`，UID 0/1047/2000），是开机扫描 `/data/tombstones` 既有 100 个条目（最新 `tombstone_09` / `.pb` 修改时间 `12-26 18:36`，早于 S109 启动 `18:51`）时跳过非 app UID 的历史文件；启动后无新 tombstone（最新仍 18:36）。非新崩溃；不改。

## 9. `RkpdWidevine: ... Failed to get property: ERROR_DRM_CANNOT_HANDLE`（A10 旁注）

- 计数/原始上下文：`18:52:24.011` `WidevineProvisioner` worker 启动 → `18:52:24.080` `RkpdWidevine: Something went wrong. Will not provision widevine certificates.` / `java.lang.IllegalArgumentException: Failed to get property: ERROR_DRM_CANNOT_HANDLE`（20 行 RkpdWidevine 输出，1 次任务）→ 同段 `WVCdm`（pid 1162，Widevine HAL 1.3）先记录 `Keybox error: 25. Falling back to L3`、`App requested unknown string property provisioningModel`（18:52:24.077），随后 `L3 Terminate`；`WM-WorkerWrapper: Worker result SUCCESS`。
- 源码/机制（静态）：`packages/modules/RemoteKeyProvisioning/app/src/com/android/rkpdapp/provisioner/WidevineProvisioner.java:107-121` `isProvisioningNeeded()` 查询 `getPropertyString("provisioningModel")`；仅当为 `PROV4`/`SIGMA` 且 `systemId == Integer.MAX_VALUE` 才做远端发证；`:134-145` 捕获所有异常（含 `IllegalArgumentException`）记录 `Something went wrong. Will not provision widevine certificates.` 并返回 false，`doWork()` 返回 `Result.success()`。原厂 Widevine HAL 为 `16.0.1@003` L3 插件（`android.hardware.drm@1.3::IDrmFactory/widevine` 已注册，`WVCdm` 日志 `L3 Initialized`），不实现 Android 14+ Provisioning 4.0/Sigma 的 `provisioningModel` 属性，因此该查询返回 `ERROR_DRM_CANNOT_HANDLE`；同时 L1 初始化因缺少 `widevine.mdt`/keybox 报 `Keybox error: 25` 回退 L3（属 H1/无原厂 Widevine L1 keybox 同场现象）。
- 结论（一句话）：**RkpdWidevine 该条不是 Widevine L3 会话故障，也不是新 TEE 回归：原厂 Widevine 16 L3 HAL 不认识 `provisioningModel` 属性导致 Rkpd 的 Provisioning 4.0/Sigma 检查抛 `ERROR_DRM_CANNOT_HANDLE` 并由 Worker 捕获后 SUCCESS 跳过；WVCdm 同场 `Keybox error: 25` 回退 L3 与 H1（无 L1 keybox/widevine.mdt）同源，但 S71 已实测 L3 会话可用。**
- 处置：不改 Widevine/TEE/RKPD 代码，不注入 keybox，不改 `nabu-tee --ro-persist` 诊断逻辑。归类：`外部组件固有限制 / 原厂 Widevine 16 L3 与 Android 17 RKPD provisioning 检查不匹配`。

## 边界与验证说明

- 本轮未刷机/未重启/未改分区/未改 sepolicy；设备操作全部只读（`ls/find/cat/getprop/dumpsys/logcat -d/service list/pm list features/pm list packages` 与 `su -c ls`）。
- 仅修改 `rootdir/etc/init.qcom.rc`（删除 5 个 service 块）与新增本文件；无新增 `patches/s110-a21-sepolicy.patch`（本任务无 sepolicy 需求）。
- 待父代理验证：合入后构建 `vendor.img` 并刷入 `vendor_a` 后冷启，`logcat -b all -d | grep -E "Could not start service|service .* not found"` 应只剩 A16 的 `vendor.energy-awareness`（若尚未合入）而不再有 `nqnfcinfo/ptt_socket_app/mlid/loc_launcher`；`/vendor/etc/init/hw/init.qcom.rc` 中 5 个 service 消失且无 `start ... not found`；同时回归蓝牙开/配对、`qti-hta` NNAPI、显示/SF、Widevine L3 会话确认不受影响。
