# nabu_ack73 三仓可复现构建说明（S115）

本说明对应小米平板 5（`nabu`）ACK 7.3.2 / crDroid Android 17 集成内核。
目标是在完整的 crDroid/A17 源码树上，仅额外准备三个项目仓库即可构建并刷入
可启动镜像（含 KernelSU root、QTI Spectra 相机、NPU、FastRPC 与 A11/A12/A13/A14/B5 修复）。

## 三个项目仓库与固定版本

| 仓库 | 放置路径 | 分支 / 提交 |
|---|---|---|
| 集成内核 | `kernel/xiaomi/nabu-7.3`（`BoardConfig.mk` 的 `TARGET_KERNEL_SOURCE`） | `m3-crdroid-integrated` @ `7b546070b167109c22da5616e7ff671dfa1d415b`（S115 双击唤醒时序修复，待上机；GitHub: `q2wip/kernel_xiaomi_nabu_ack73`） |
| 设备树 | `device/xiaomi/nabu_ack73` | `main`（含 S114 蓝牙电量覆盖与 S115 镜像检查；GitHub fork: `q2wip/android_device_xiaomi_nabu`，上游 `crdroidandroid/android_device_xiaomi_nabu` `17.0`） |
| Vendor | `vendor/xiaomi/nabu` | crdroid-gitlab `17.0` @ `630b7394da94cbf9d61d959fa4d2be338ffb58d3` |

完整 crDroid/A17 源码树需先按常规准备好（`lunch lineage_nabu_ack73-cp2a-userdebug`）。
集成内核通过 symlink 暴露为 `kernel/xiaomi/nabu-7.3`：

```sh
cd /path/to/crdroid
ln -s /path/to/integrated-kernel kernel/xiaomi/nabu-7.3
```

`crdroid.dependencies` 不再引用默认 4.14 `kernel/xiaomi/nabu`；该 4.14 树与本产品无关。

已发布仓库：

- 设备树 fork：<https://github.com/q2wip/android_device_xiaomi_nabu>（`main`，基于上游 `crdroidandroid/android_device_xiaomi_nabu` `17.0` 逐提交叠加）
- 集成内核：<https://github.com/q2wip/kernel_xiaomi_nabu_ack73>（`m3-crdroid-integrated`）
- Vendor 继续使用 crDroid GitLab 上游 `crdroidandroid/proprietary_vendor_xiaomi_nabu` @ `17.0`，不另存副本

## 构建主机依赖

- AOSP/crDroid 构建环境（JDK、Clang、Python 3、Ninja/Soong 等）。
- 主机 **meson >= 1.4**（`gpu/mesa3d_cross.mk` 需要）。按以下任一方式提供：
  - 安装到 PATH：`pip install --user meson`；
  - 或设置 `MESA3D_MESON=/path/to/meson`；
  - 或放到 `~/nabu-ack73/tools/meson/meson`（既有构建机路径）。
  `tools/build-images.sh` 会自动检测并强制校验版本。
- 共享上游树（`external/mesa3d`、`external/minigbm`、`external/v4l2_codec2`、
  `build/soong` 等）保持上游基线；需要改变共享树行为时，统一使用设备树预构建覆盖。

## 一键构建（fastboot 镜像 + KernelSU boot）

```sh
cd /path/to/crdroid
device/xiaomi/nabu_ack73/tools/build-images.sh
```

脚本会：

1. 校验三仓路径、`fastrpc/libcdsprpc.so` 与 meson 版本；
2. 执行 `m -j4 bootimage vendorbootimage vendorimage odmimage`，输出到
   `out/target/product/nabu_ack73/`；
3. 使用 `tools/build-ksu-lkm.sh` 从 `prebuilt/kernelsu/KernelSU-v3.3.2/kernel`
   构建与当前内核 release 匹配的 `kernelsu-nabu-<release>.ko`（临时放宽 modpost，
   构建后自动恢复内核树）；
4. 使用 `tools/patch-boot-kernelsu.sh`（`ksud boot-patch --kmi android18-7.3
   --allow-shell`）把启动镜像重打包为 128 MiB 的 `boot-ksu-128.img`；
5. 把 `boot-ksu-128.img`、`vendor_boot.img`、`vendor.img`、`odm.img` 与
   `SHA256SUMS` 汇集到输出目录（默认
   `~/nabu-ack73/ack73-work/integrated/build-logs/s107-dist/`）。

手动完整 OTA 构建可用 `m -j4 bacon`；其生成的 `boot.img` 不含 KernelSU，
需要 root 时用 `tools/build-ksu-lkm.sh` + `tools/patch-boot-kernelsu.sh` 替换 boot。

## 双击唤醒镜像检查

S113-Mesa 和 S114 曾为匹配旧 boot 而退回 `10f9710b73` 生成 vendor，覆盖了
S113 实测版的双路 DSI 停流通知。S113 整理版 `db8b8ef81d` 还会提前取消休眠命令。
请使用含 `7b546070b1` 的集成内核，成套构建配套镜像。上表给出本地提交，
从远端取源码前应确认该提交可用。

`tools/build-images.sh` 在打包后自动检查实际 EROFS 镜像。直接执行
`m vendorimage` 或构建 OTA 时，另在 Android 根目录检查产物。

```sh
out=out/target/product/nabu_ack73
device/xiaomi/nabu_ack73/tools/check-dt2w.sh "$out/vendor.img" \
    "$(cat "$out/obj/KERNEL_OBJ/include/config/kernel.release")"
```

脚本使用 GNU readelf 及支持 `--cat` 的 dump.erofs，后者不可用时改用
Android 主机工具 fsck.erofs 临时解包。检查涵盖模块发行号、加载配置、
面板漏通知告警标记及 msm 模块中的 DRM 通知调用点数量。后两者是当前
arm64 构建的静态特征，改动日志文案、驱动结构或编译器后需复核。
通过检查后仍需实测物理双击、关闭开关负例和拔线休眠。

## 三仓内已归档的构建前提

- **统一 DTB**：`BoardConfig.mk` 设置 `TARGET_KERNEL_DTB :=
  qcom/sm8150-xiaomi-nabu-s102.dtb` 且 `TARGET_DTB_LIST_WILDCARD :=
  qcom/sm8150-xiaomi-nabu-s102`，`vendor_boot` 内含 Spectra 相机、NPU、
  CDSP `dma-coherent` 节点。
- **KernelSU**：`prebuilt/kernelsu/ksud`（x86-64 主机工具）与
  `prebuilt/kernelsu/KernelSU-v3.3.2/kernel`（LKM 源码，GPLv3）已随设备树归档；
  需要自身内核 release 的 `kernelsu.ko` 由脚本现编。
- **FastRPC**：`fastrpc/libcdsprpc.so` 为 S102-A11 生产版二进制
  （SHA-256 `2de10c73a2952b3f75f2a56e802c7f0597e908c75859e610a6471ee7023b2482`），
  现已纳入设备树 git 跟踪；`fastrpc/patches/` 保留两份源码补丁。
- **RPMB/TEE**：`init.nabu-ack73.rc` 加载 in-tree
  `/vendor/lib/modules/nabu_rpmb.ko`。
- **v4l2_codec2 预构建覆盖**：`v4l2_codec2/libv4l2_codec2_{common,components,v4l2}.so`
  为 S102-final v6 已知可用库（含 S59/S60 修复与 S73/S75 补丁），安装为
  `*_nabu.so` 后由 init `on post-fs` bind-mount 覆盖 stock 路径；无需依赖共享树
  `external/v4l2_codec2` 的未提交状态即可构建 Iris Codec2 功能，哈希见
  `v4l2_codec2/SHA256SUMS`。
- **相机 HAL 开关**：`device.mk` 在 product 阶段默认
  `TARGET_USES_QTI_CAMERA_ISP ?= true`（`ro.hardware.camera=qcom`）；设
  `TARGET_USES_QTI_CAMERA_ISP=false` 回退 `camera.nabu`。

## 共享上游树与设备树预构建覆盖

共享上游树（`external/mesa3d`、`external/minigbm`、`external/v4l2_codec2`、
`build/soong` 等）保持上游基线，不在共享树或设备树保留共享树补丁文件；需要改变
共享树行为时统一使用设备树预构建覆盖（`v4l2_codec2/`、`wifi-hal/`、`mesa_egl/`、
`mesa_vulkan/`、`prebuilt/minigbm/`、`drm_hwcomposer/` 等）：预构建二进制连同
`SHA256SUMS`、README 放入设备树，用唯一 `*_nabu` 模块名安装，init 在 `on post-fs`
bind-mount 覆盖原厂路径，sepolicy 将原名与 `_nabu` 文件都标为
`same_process_hal_file`。

## 刷写注意

- 先按既有流程做 fastbootd/bootloader 只读门禁，并在 `q3in:~/nabu-ack73/backups/`
  新建 7 分区备份 + 目录内 `sha256sum -c`。
- `boot` 用 `boot-ksu-128.img`（无 AVB footer，128 MiB）；`vendor_boot` 用新
  `vendor_boot.img`；`vendor` 与 `odm` 为逻辑分区，在 fastbootd 写入。
- 本机设备为 slot A、SELinux Permissive、解锁状态；不改 `persist`/`modemst`/`fsg`/GPT。
