# libwifi-hal 预构建覆盖（S110-A8）

`wifi-hal/libwifi-hal.so` 是 S102-final v6 已验证的 `libwifi-hal.so`
（663,488 B，SHA-256
`aee448dd4afe8e0f1cbceb23015e7e91f49ccde2ec24b579c76ccdc9707c42ad`）。

## 来源

- 直接来源镜像：`q3in:~/nabu-ack73/backups/20261226-174532/vendor_a.img`
  （EROFS，676,560,896 B，SHA-256
  `315dc5a0593756cd6780384f5bbaf5ec2610e40817f24bdfc040b0b8cbc10ba6`），
  路径 `/lib64/libwifi-hal.so`（设备上即 `/vendor/lib64/libwifi-hal.so`）。
- 同一文件也保存在 `q3in:/tmp/s102-a8/vendor/lib64/libwifi-hal.so` 与
  `q3in:~/nabu-ack73/ack73-work/integrated/build-logs/s102-final/vendor/lib64/libwifi-hal.so`，
  SHA-256 一致。
- 源码语义对应 `hardware/qcom-caf/wlan` 的 S96 提交
  `8f906643d3ac649e76a83d9187978f35ea96d967`：对
  `acquire_supported_features` 与 `wifi_get_logger_supported_feature_set`
  仅把 `ret == WIFI_ERROR_NOT_SUPPORTED`（`-3`）的 `ALOGE` 降级，不改变返回码。
  S107 全量重建时该共享树回到上游 `fdffc7b`，产物回退成 `68c278f9…`
  （每约 3 s 打印一对 `Error:-3`），因此改为设备树预构建覆盖。

## ABI 与验证

- `libwifi-hal.so` SONAME 不变；`DT_NEEDED` 12 项（`libcld80211.so`、
  `libcrypto.so`、`libpasn.so`、`libbase.so`、`libcutils.so`、`liblog.so`、
  `libnl.so`、`libutils.so`、`libc++.so`、`libc.so`、`libm.so`、`libdl.so`）
  与回退版完全一致。
- 导出动态符号 732 项（全局定义，去重）与回退版 `68c278f9…` 完全一致。
- 反汇编确认本二进制包含 2 处 `cmn w0, #0x3`（`-3` 判断，地址
  `0x7b8f0`、`0x8c1c8`），回退版为 0 处；`device.mk` 的
  `hardware/qcom/wlan` 遗留命名空间已由 S102 补丁移除，本二进制来自
  `hardware/qcom-caf/wlan` 链路。
- `wifi-service` 是唯一映射 `/vendor/lib64/libwifi-hal.so` 的进程
  （`hal_wifi_default`）；源文件与目标文件在 `file_contexts` 中均标
  `same_process_hal_file`（属于 `vendor_file_type`，非 coredomain 的
  `hal_wifi_default` 保留原有读写执行权限），并复用 `init.te` 既有的
  `allow init same_process_hal_file:file mounton`。

## 安装与挂载

- 模块 `libwifi-hal_nabu` 安装为 `/vendor/lib64/libwifi-hal_nabu.so`；
  `device.mk` 同时显式保留 stock `libwifi-hal`，确保目标
  `/vendor/lib64/libwifi-hal.so` 始终存在；不使用 `stem`/`overrides`，
  不产生同名模块或重复 ninja 输出。
- `init.nabu-ack73.rc` 在 `on post-fs` 执行
  `mount none /vendor/lib64/libwifi-hal_nabu.so /vendor/lib64/libwifi-hal.so bind`，
  早于 `on boot` 的 `class_start hal`（`android.hardware.wifi-service` 启动）。

校验：

```sh
(cd wifi-hal && sha256sum -c SHA256SUMS)
readelf -d wifi-hal/libwifi-hal.so | grep -E 'SONAME|NEEDED'
```
