# libEGL_mesa 预构建覆盖（S110，恢复 S96 HWUI FP16 / wide gamut 修复）

`mesa_egl/libEGL_mesa.so` 是 S96/S102-final 已验证的 Mesa EGL 库
（339,624 B，SHA-256
`102c594e71df2805a3bb8763028e65af1db40ac73df08796583ceb3c1f43ecb1`）。

## 回归证据

- S102-final v6 `vendor_a.img`（SHA-256 `315dc5a0…`）内
  `/lib64/egl/libEGL_mesa.so`、`build-logs/s102-final/vendor/lib64/egl/libEGL_mesa.so`
  均为上列 S96 良好哈希；设备 S107/S108 当前
  `/vendor/lib64/egl/libEGL_mesa.so` 为 339,184 B、SHA-256
  `11cdf91215f4c778fedc4a17aeea114cf06b38975c54e2f2e38720bec7494390`，与当前
  `out/target/product/nabu_ack73/vendor/lib64/egl/libEGL_mesa.so` 一致。
- `external/mesa3d` 已回到上游 `875160ed32c`，`src/egl/drivers/dri2/egl_dri2.c:668`
  恢复无条件 `EXT_pixel_format_float = EGL_TRUE`；S96 补丁 0003 缺失。
  符号对比：S96 二进制额外引用 `driGetConfigAttrib`（检查浮点 DRI config），
  当前回退二进制无该符号；其余 SONAME/12 项 `DT_NEEDED`/47 项全局导出符号一致。
- 当前设备 `logcat -b main` 过滤 adbd 后 `Device claims wide gamut` 计数为 0，
  但 main 缓冲仅保留 20:15:34 之后（启动后约 5023 s，缓冲已滚动）；映射
  `libEGL_mesa.so` 的进程最晚启动时间为启动后 677 s（约 19:03），启动期
  HWUI 告警已不在环形缓冲内。因此以哈希/源码/符号判定该 S96 修复确实回退，
  恢复此已知良好二进制（独立提交，可按需单独取舍）。

## 安装与挂载

- 模块 `libEGL_mesa_nabu` 安装为
  `/vendor/lib64/egl/libEGL_mesa_nabu.so`；目标 stock
  `/vendor/lib64/egl/libEGL_mesa.so` 仍由 gpu/Mesa 构建保留。
- 源/目标在 `file_contexts` 中同为 `same_process_hal_file`（系统默认
  `/(vendor|system/vendor)/lib(64)?/egl(/.*)?` 已覆盖，本树再加显式条目）；
  复用 `allow init same_process_hal_file:file mounton`。
- `init.nabu-ack73.rc` 在 `on post-fs` 执行
  `mount none /vendor/lib64/egl/libEGL_mesa_nabu.so /vendor/lib64/egl/libEGL_mesa.so bind`，
  早于 zygote/app/surfaceflinger 加载 EGL。
- ABI：SONAME `libEGL_mesa.so`、NEEDED 12 项与回退版一致；仅依赖当前已有的
  `libgallium_dri.so`，无需覆盖 libgallium。

校验：

```sh
(cd mesa_egl && sha256sum -c SHA256SUMS)
readelf -d mesa_egl/libEGL_mesa.so | grep -E 'SONAME|NEEDED'
```
