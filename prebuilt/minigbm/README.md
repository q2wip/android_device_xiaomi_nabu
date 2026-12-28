# S112f 扫描模式修复

本轮验证基线为设备树 4a6fec9、内核 10f9710b73ec（S112c）和 vendor/xiaomi/nabu 630b7394。S112d 的全端口 guard 未纳入此组合。保留 CamX outputFormat=0。

640×480 ImageReader 用途为 0x20003。相机写入且 CPU 读取的线性 NV12 输出按 64 行对齐 Y 平面，UV 平面行数为 Y 的一半。UV 起始偏移由 0x4b000 调整到 0x50000，覆盖 IPE 所需的 0x78000 字节。排除硬件编码器、UBWC 和 P010。

预构建库基于 external/minigbm ce79bbee67b3e2ea7abb110e1415e9ceceaa6471。源码差异见 patches/shared-trees/minigbm-camera-nv12.patch。使用独立 msm.c 副本及该产品 arm64 vendor libminigbm_gralloc 的 Soong 编译、链接和 strip 命令重建，未修改共享源码。替换前请核对 ABI、原库和预构建 SHA-256。

tools/build-images.sh 在 DIST 生成修复后的 vendor.img。单独运行 m vendorimage 不含此步骤。已有匹配的 EROFS 镜像、产品打包配置和 host 工具时，也可在设备树下运行以下命令。

    tools/pack-camera-vendor.sh /path/to/S112c/vendor.img /path/to/dist/vendor.img

脚本校验输入原库、重建 AVB 哈希树，并解包对比文件内容。重新打包的时间戳等元数据可能改变镜像哈希。实机验证使用 vendor SHA-256 21d59ebf2205fdf94d04969cb072a212a2aeff4d37b37cca0236176c57aac332。
