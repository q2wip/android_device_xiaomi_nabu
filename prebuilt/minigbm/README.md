# S112f 扫描模式修复（设备树预构建覆盖）

本轮验证基线为设备树 4a6fec9、内核 10f9710b73ec（S112c）和 vendor/xiaomi/nabu 630b7394。S112d 的全端口 guard 未纳入此组合。保留 CamX outputFormat=0。

`prebuilt/minigbm/libminigbm_gralloc.so`（SHA-256 `689b32dc621651dce28c5abad01f0ba204abb083ab1458855d093b309440d0fd`）由 `Android.bp` 作为 `libminigbm_gralloc_nabu` 安装到 `/vendor/lib64/libminigbm_gralloc_nabu.so`；`rootdir/etc/init.nabu-ack73.rc` 在 `on post-fs` 将其 bind-mount 到原厂 `/vendor/lib64/libminigbm_gralloc.so` 路径，避免修改共享树 `external/minigbm`。`display/sepolicy/file_contexts` 将原名和 `_nabu` 文件都标记为 `same_process_hal_file`。

640×480 ImageReader 用途为 0x20003。相机写入且 CPU 读取的线性 NV12 输出按 64 行对齐 Y 平面，UV 平面行数为 Y 的一半。UV 起始偏移由 0x4b000 调整到 0x50000，覆盖 IPE 所需的 0x78000 字节。排除硬件编码器、UBWC 和 P010。

预构建库基于 `external/minigbm` `ce79bbee67b3e2ea7abb110e1415e9ceceaa6471`。源码差异见 `patches/shared-trees/minigbm-camera-nv12.patch`，该补丁只作重建凭据，未应用到共享树。使用独立 `msm.c` 副本及该产品 arm64 vendor `libminigbm_gralloc` 的 Soong 编译、链接和 strip 命令重建，未修改共享源码。原厂库 SHA-256 为 `22e36840da15d7b6a3c7dcffe947fe805000ab383ba318321cf73a4088a856ff`。

验证预构建文件：

```sh
(cd prebuilt/minigbm && sha256sum -c SHA256SUMS)
```

`libminigbm_gralloc_nabu` 已加入 `display/display.mk` 的 `PRODUCT_PACKAGES`；常规 `m vendorimage` 会把它安装进 vendor 镜像，不再需要后处理重打包脚本。

集成内核后续已推进到 S113 `db8b8ef81d`；若用该内核做全量构建，必须成套重建并刷入匹配 vermagic 的 boot/vendor_boot/vendor/odm，本预构建模块覆盖尚未与该内核组合实测。
