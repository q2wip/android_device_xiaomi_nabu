# Turnip Vulkan 预构建覆盖（S113-Mesa，64 KiB IOVA 对齐）

`mesa_vulkan/vulkan.freedreno.so` 是带 64 KiB VM_BIND IOVA 对齐修复的 Mesa
Turnip Vulkan HAL（13,739,200 B，SHA-256
`244907ecbc438f978632c1cd05f9d96478da7dc947fd4cfeb486a7a04b326d0d`）。

## 根因与改动

- A640（Adreno 640）CCU 会读取 render target 所在 64 KiB 块的起始地址；
  Mesa Turnip 在 VM_BIND 启用时由用户态 `tu_allocate_userspace_iova()` 按
  `os_page_size`（4 KiB）打包 IOVA，render target 可能落在 64 KiB 块中间，
  导致 CCU 64 KiB block-start 读触发 SMMU translation fault。
- 2026-12-28 15:19 崩铁（`com.miHoYo.hkrpg`）Vulkan 实测故障：
  `gpu fault ... iova=0x117f90000 dir=READ type=TRANSLATION source=CCU` →
  `hangcheck recover! offending task: UnityGfxDeviceW`；VM_BIND 下整 VM 被
  标为不可用，Unity 报 `Vulkan GPU hang, error code: -4`
  （`VK_ERROR_DEVICE_LOST`），渲染线程卡在 `drm_syncobj_array_wait_timeout`，
  画面冻结。详细分析见 `reports/bringup/runtime/S7/agent-gpu-display.md`。
- 内核 `msm_gem_vma.c` 已有的 64 KiB 对齐只覆盖 kernel-managed VM（GLES），
  本预构建覆盖补齐 Turnip VM_BIND 用户态路径：`external/mesa3d`
  `875160ed32c` 基线的 `src/freedreno/vulkan/tu_knl_drm.cc` 中
  `tu_allocate_userspace_iova()` 把普通与 REPLAYABLE 的非 `client_iova`
  分配对齐从 `os_page_size` 提高到
  `MAX2((uint64_t)os_page_size, (uint64_t)0x10000)`。共享树 `external/mesa3d`
  构建后已恢复干净基线，不保留补丁文件；本预构建二进制为准。

## ABI 与验证

- 旧设备库（`/vendor/lib64/hw/vulkan.freedreno.so`）SHA-256
  `4e0ad2e76cab84910cb175952a1d379273c550a800dc00bec5eeff682b969527`，
  新预构建 SHA-256 见上；文件大小均为 13,739,200 B。
- SONAME 均为 `vulkan.freedreno.so`；12 项 `DT_NEEDED` 与 `FLAGS`
  （`SYMBOLIC BIND_NOW`）一致。
- 集成基线：设备树 S112f `b69d48f`、内核 `10f9710b73ec`（S112c，与当前设备
  运行内核一致）、vendor/xiaomi/nabu `630b7394`。静态验证：`m vulkan.freedreno`
  构建成功；ABI 对比通过。**实机 64 KiB 对齐及崩铁 Vulkan 长稳待刷入后实测。**

## 安装与挂载

- 模块 `vulkan.freedreno_nabu` 由 `Android.bp` 安装为
  `/vendor/lib64/hw/vulkan.freedreno_nabu.so`；原路径
  `/vendor/lib64/hw/vulkan.freedreno.so` 仍由 `gpu/Android.mk` 的 Mesa 构建保留。
- `device.mk` 的 `PRODUCT_PACKAGES` 加入 `vulkan.freedreno_nabu`。
- `rootdir/etc/init.nabu-ack73.rc` 在 `on post-fs` 执行
  `mount none /vendor/lib64/hw/vulkan.freedreno_nabu.so /vendor/lib64/hw/vulkan.freedreno.so bind`，
  早于 zygote/应用加载 Vulkan。源与目标均在 `sepolicy/vendor/file_contexts`
  标为 `same_process_hal_file`，复用 `allow init same_process_hal_file:file mounton`。
- GLES 路径不受影响；Vulkan 进程的 `maps` 实测约 9k（GLES 路径约 61k 会撞
  `vm.max_map_count=65530`），因此该覆盖也避免 GLES 的 VMA 耗尽问题。

校验：

```sh
(cd mesa_vulkan && sha256sum -c SHA256SUMS)
readelf -d mesa_vulkan/vulkan.freedreno.so | grep -E 'SONAME|NEEDED'
```
