# Bluetooth APK 预构建覆盖（S114-BT，HFP 电量回退）

`bluetooth/Bluetooth.apk`（6,519,214 B，SHA-256
`39faa29cbd416e70e6c8810931faf10fbe89900bb185759726b8b5320d43ff72`）
基于当前共享树 `packages/modules/Bluetooth` HEAD `e759145369`（branch
`17.0`，merge `lineage-24.0`）构建，仅包含
`android/app/src/com/android/bluetooth/btservice/RemoteDevices.java`
的 25 行修复。APK 保持 package `com.android.bluetooth`、`versionCode=37`、
`versionName=17`，签名证书与 stock 相同（`CN=com.android.bluetooth.services`，
cert SHA-256 `a6ccc500ff0e7421200eb66a7fe174ef1b00e52ca91727070cbedf061ff76c35`）。
stock APK 为 6,519,474 B，SHA-256
`9a00174f718253e15036687489d8ba9d147bbb91ad08899f5b7767f4e274c6e6`。

## 根因（静态 / 设备只读 / Android 运行时）

- 已配对耳机 `LILY PODS`（`88:82:79:E5:8A:C4`）在 HFP 连接时发送
  `AT+BIND=2`（声明支持 HF indicator Battery Level），但之后电量只通过 Apple
  vendor-specific `AT+IPHONEACCEV=2,1,9,2,0`（9→100%）和
  `AT+IPHONEACCEV=2,1,8,2,0`（8→90%）上报，从未发送
  `AT+BIEV=2,<value>`。BR/EDR SDP 无 `0x180F`，`BatteryService`（BAS）也没有
  连接设备，HFP 是唯一电量来源。
- Android 17 Bluetooth 模块 flag
  `com.android.bluetooth.flags.enable_battery_level_update_only_through_hf_indicator=true`
  （`flags/hfp.aconfig`，提交 `14e8468083`）。当前构建生成的
  `Flags.enableBatteryLevelUpdateOnlyThroughHfIndicator()` 直接 `return true;`；
  设备上曾用 root `device_config override` 设为 false 并重启蓝牙，仍输出忽略日志
  （flag 已编译进 APK）。`HeadsetStateMachine.processAtBind` 在 `AT+BIND=2`
  时设置 `mHfpBatteryIndicator=true`，随后
  `RemoteDevices.onVendorSpecificHeadsetEvent` 无条件丢弃
  `AT+IPHONEACCEV`/`AT+XEVENT` 电量更新，因此界面始终拿不到电量。
- 修复：新增 `mHfpBatteryIndicatorValueReceived`，仅在
  `onHfIndicatorValueChanged` 收到合法 0–100 的 HF indicator 电量（即真正收到
  `AT+BIEV`）后置 true；vendor 更新仅在 `mHfpBatteryIndicator` 与
  `mHfpBatteryIndicatorValueReceived` 同时成立时忽略；
  `setHfpBatteryIndicatorStatus(false)`（断开/reset）同时清零。这样保留 AOSP 对
  真正使用 BIEV 设备的去重意图，并兼容只声明 `AT+BIND=2` 却只用 IPHONEACCEV
  上报的耳机。

## 构建与源码状态

- 临时修改上述 `RemoteDevices.java`（+25 行；证据补丁随 S114 报告 raw 归档），
  在 `q3in:~/crd-a17` 执行 `m -j8 com.android.bt`；构建完成后已
  `git checkout --` 恢复 `packages/modules/Bluetooth` 工作树干净。
- APK 取自 `out/soong/.intermediates/packages/modules/Bluetooth/android/app/Bluetooth/android_common_apex36/Bluetooth.apk`，
  与 `out/target/product/nabu_ack73/apex/com.android.bt/app/Bluetooth@CP2A.260605.016/Bluetooth.apk`
  哈希一致。构建同时更新了
  `out/target/product/nabu_ack73/system/apex/com.android.bt.capex`，但本方案不刷
  system，仅以 vendor/init bind-mount 覆盖 APK。

## 覆盖方案与 SELinux

- `Android.bp` 用唯一模块 `Bluetooth_nabu` 安装到
  `/vendor/etc/bluetooth_nabu/app/Bluetooth@CP2A.260605.016/Bluetooth.apk`；
  `rootdir/etc/init.nabu-ack73.rc` 在 `on post-fs-data`（`enter_default_mount_ns`
  之后、composer 覆盖之后）有界 `wait` 后执行
  `mount none /vendor/etc/bluetooth_nabu/app /apex/com.android.bt/app bind`，
  早于 PackageManager 扫描和 zygote-start。
- `/apex/com.android.bt/app` 目录标签为 `system_file`，现有
  `system/sepolicy/private/init.te` 已包含 `allow init system_file:dir mounton;`；
  `/vendor/etc` 下源目录/文件默认 `vendor_configs_file`，`domain.te` 已允许所有
  domain 读取。无需新增 sepolicy。
- APEX 路径中的版本目录 `Bluetooth@CP2A.260605.016` 与当前平台构建绑定；如果
  后续平台升级改变该版本字符串，必须同步更新 `sub_dir` 与 init 路径。
- APK 的 package/versionCode/签名均与 stock 一致，PackageManager 以原路径扫描时
  仍是同一系统包；`/data/dalvik-cache` 中旧 oat 若校验和不匹配会失效并回退/重编。

## 校验

```sh
(cd bluetooth && sha256sum -c SHA256SUMS)
# 设备上：
sha256sum /apex/com.android.bt/app/Bluetooth@CP2A.260605.016/Bluetooth.apk
#   期望 39faa29cbd416e70e6c8810931faf10fbe89900bb185759726b8b5320d43ff72
grep -F '/vendor/etc/bluetooth_nabu/app /apex/com.android.bt/app' /proc/1/mountinfo
dumpsys package com.android.bluetooth | grep -E 'versionCode|signatures'
```

连接 `LILY PODS` 后，logcat 应出现
`BluetoothRemoteDevices: Updated device XX:XX:XX:XX:8A:C4 battery level to 100%`，
不再出现 `Ignoring Battery Level update through vendor specific command...`，系统
蓝牙设置/连接设备界面显示耳机电量。
