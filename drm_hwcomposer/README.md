# drm_hwcomposer 预构建覆盖（S110-A22）

`drm_hwcomposer/android.hardware.composer.hwc3-service.drm` 是 S96/S102-final
已验证的 warn-once `drm_hwcomposer` 服务二进制（389,208 B，SHA-256
`14a3344071b4b1de6d55835090b2f2978ce9a1ae5c4becdf0a26aeb59d7f2419`）。

## 来源与二进制同一性

- 来源镜像：`q3in:~/nabu-ack73/backups/20261226-174532/vendor_a.img`
  （EROFS，676,560,896 B，SHA-256
  `315dc5a0593756cd6780384f5bbaf5ec2610e40817f24bdfc040b0b8cbc10ba6`），
  APEX 路径 `/apex/com.android.hardware.graphics.composer.drm_hwcomposer.apex`
  （5,144,576 B，SHA-256
  `9756d441255b7c6962e89f81d659a65a133b97a8d6e112e04a63ad1c6325f145`，
  与 `build-logs/s102-final/vendor/apex/` 中同一文件一致）。
- 该 APEX 内 `apex_payload.img`（5,009,408 B，ext4，SHA-256
  `921557b2fbd47f3fcbbaf21a060ee500dc8365ed6684e83df4d963982fedc95b`）
  的 `/bin/hw/android.hardware.composer.hwc3-service.drm` 即本二进制。
- 源码补丁：`external/drm_hwcomposer` 提交
  `f564f37b4928b50b7d630f603843c0f5a9a31c62`（父提交 `87daba8`）：
  在 `GetUsablePlanes()` 中按 `(crtc_id, plane_id)` 用 `static mutex + set`
  对 `Encountered multiple cursor planes... Ignoring plane ...` 仅告警一次。
  S107 全量重建时共享树回到 `87daba8`，当前 out/设备 APEX 回退为
  `1493bccd…`、二进制回退为 `74eb20c8…`（385,048 B），cursor plane 85
  告警复发（启动到 20:31 已 378 条）。
- ABI 校验：ELF64 AArch64 PIE、解释器 `/system/bin/linker64`；15 项
  `DT_NEEDED` 与当前回退二进制逐行一致；动态导出全局符号 17 项一致；
  未定义符号仅比回退版多 `strtof@LIBC` 与
  `android::base::GetProperty(...)`（无任何被移除符号），所需库均在
  现有 APEX/系统内。反汇编中字符串变为
  `Encountered multiple cursor planes for CRTC %u. Ignoring plane %u`
  （文件偏移 `0x8256`）；告警调用点 `0x28e14` 为 `mov w0, #5`
  （`ANDROID_LOG_WARN`）、`adr` tag、`adrp/add` 上述格式串、`mov w3/w4`
  传入 crtc/plane id、`bl __android_log_print`，紧随其后
  `bl std::__1::mutex::unlock`；告警调用被 set 插入结果和 mutex 保护。

## 覆盖方案、时序与 mount namespace 论证

composer 内嵌在 vendor APEX（`/apex/com.android.hardware.graphics.composer/`），
不是 `/vendor/bin/hw` 的独立文件。经核对采用**目录级 bind-mount 到 APEX
`bin/hw` 目录**（未采用整包 APEX 替换，避免改动 stock APEX 安装图与签名/重复
ninja 输出风险；也未采用对 APEX 可执行文件直接 bind，因为该文件在 APEX 内
xattr 标记为 `hal_graphics_composer_default_exec`（`exec_type`），
`system/sepolicy/private/domain.te` 的
`neverallow { domain ... } exec_type:dir_file_class_set mounton` 禁止任何
domain（含 init）在其上 mounton，编译策略会直接报错）。

APEX 内部 `bin/hw` 目录的标签是 `vendor_file`（`ls -ldZ` 实测），
`domain.te` 的 vendor_file_type mounton neverallow 明确排除 init；因此新增
`allow init vendor_file:dir mounton;` 即可（见
`sepolicy/vendor/s110_a8_a22_override.te`）。源目录
`/vendor/bin/drm_hwcomposer_s96/`（默认 `vendor_file`）内仅含同名文件
`android.hardware.composer.hwc3-service.drm`（`file_contexts` 标
`hal_graphics_composer_default_exec`，与 APEX 原文件标签一致），bind 后服务
路径解析到该文件，权限语义与 stock 相同。

时序与 namespace 证据（设备 `2d3c290a`，S108，`ro.init.mnt_ns.count=2`
Partial Mode）：

- `apexd-bootstrap` 在 early-init（18:51:54.868）激活 5 个 bootstrap APEX；
  `init` 于 18:51:56.358 进入 `on post-fs` 时**仍在 bootstrap 挂载命名空间**
  （`setupMountNamespaces` 将 `/apex` 设为 `MS_PRIVATE` 并在 bootstrap 中
  bind 到 `/bootstrap-apex`）。因此若在 `on post-fs` mount 只会作用于
  bootstrap 私有 `/apex`，对 default 命名空间里的服务不可见。
- system `init.rc` 的 `on post-fs-data` 于 18:51:57.711 执行
  `enter_default_mount_ns`（日志 `Switched to default mount namespace`），
  随后 normal `apexd` 在 18:51:57.914 激活 41 个包（composer 从
  `/vendor/apex/...apex` 挂载到 `/apex/com.android.hardware.graphics.composer@1`，
  当前 `/proc/1/mountinfo` 为 loop12），18:51:57.916 `apexd.status=activated`。
- vendor `on post-fs-data` 于 18:51:59.374 执行（解析顺序在 system `init.rc`
  之后），`on boot` 于 18:52:00.438 触发，`vendor.hwcomposer-3` 于
  18:52:00.574 启动。composer PID 1173 的 `/proc/1173/ns/mnt` 与
  `/proc/1/ns/mnt` 相同（`mnt:[4026532521]`），说明服务与 init 同处 default
  mount namespace。
- 因此将 mount 放在 vendor `on post-fs-data`，先调用
  `enter_default_mount_ns`（已在 default 时为 no-op），再有界
  `wait /apex/com.android.hardware.graphics.composer/bin/hw/android.hardware.composer.hwc3-service.drm 5`
  （5 s 超时，失败只记日志不会永久卡死），然后
  `mount none /vendor/bin/drm_hwcomposer_s96 /apex/com.android.hardware.graphics.composer/bin/hw bind`。
  此时 normal apexd 已完成挂载且之后不会重新挂载该 APEX；服务在后续
  `on boot` 的 `class_start hal` 启动，执行到 S96 二进制。

## 安装与校验

- 模块 `drm_hwcomposer_s96_nabu` 使用唯一模块名/安装目录，`stem` 生成
  APEX 内部同名文件，安装到
  `/vendor/bin/drm_hwcomposer_s96/android.hardware.composer.hwc3-service.drm`；
  不覆盖 stock 模块名、不用 `overrides`，输出路径与 stock APEX 不重叠，无重复
  ninja 目标。
- 设备验证：
  `sha256sum /apex/com.android.hardware.graphics.composer/bin/hw/android.hardware.composer.hwc3-service.drm`
  应为 `14a33440…`；`/proc/1/mountinfo` 应出现
  `/vendor/bin/drm_hwcomposer_s96` 到 `/apex/.../bin/hw` 的 bind；
  `logcat` 中 `Encountered multiple cursor planes for CRTC 91. Ignoring plane 85`
  每次启动最多 1 条。

校验：

```sh
(cd drm_hwcomposer && sha256sum -c SHA256SUMS)
readelf -d drm_hwcomposer/android.hardware.composer.hwc3-service.drm | grep NEEDED
```
