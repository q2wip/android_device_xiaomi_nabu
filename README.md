Device configuration for Xiaomi Mi Pad 5 (nabu)
=========================================

The Xiaomi Mi Pad 5 (codenamed _"nabu"_) is a tablet from Xiaomi.

It was released in August 2021.

## Device specifications

Basic   | Spec Sheet
-------:|:-------------------------
SoC     | Qualcomm Snapdragon 860 (7 nm)
CPU     | Octa-core (1x2.96 GHz Kryo 485 Gold & 3x2.42 GHz Kryo 485 Gold & 4x1.78 GHz Kryo 485 Silver)
GPU     | Adreno 640
Memory  | 128GB 6GB RAM, 256GB 6GB RAM, 256GB 8GB
Shipped Android Version | Android 11, MIUI 12
Battery | Li-Po 8720 mAh, non-removable
Display | IPS LCD, 1B colors, 120Hz, HDR10, Dolby Vision

## Device picture

![Xiaomi Mi Pad 5](https://cdn.cnbj0.fds.api.mi-img.com/b2c-shopapi-pms/pms_1628600350.1553788.png "Xiaomi Mi Pad 5")

## S107 三仓可复现构建与 S106 后续修复

- 构建步骤、三仓固定版本、共享树补丁与 KernelSU/FastRPC 归档见 [BUILDING.md](BUILDING.md)。
- S107 修复 unified S102 DTB 选择、`ro.hardware.camera=qcom` 产品阶段开关、in-tree `nabu_rpmb.ko` 路径，并在全量刷入后验证 A12/A13/A14 与 FastRPC/USB；报告见本地 `reports/bringup/runtime/S7/S107/REPORT.md`。
