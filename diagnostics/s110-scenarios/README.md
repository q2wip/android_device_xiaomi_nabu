# S110 场景验收只读工具包（nabu ACK 7.3.2 / crDroid A17）

本目录是 [待修复功能清单](../../../reports/bringup/runtime/S7/待修复功能清单.md) 中 **B1/B3/B4/B5/B6/B7/B8/B9/B10/B11** 及 **A1 剩余场景 / A4 / A12 / A13 / A14** 人工/受控验收的配套只读工具与中文运行手册。运行环境为本机（ADB 连接 `2d3c290a`），脚本不把大文件写到远端。

## 文件

| 文件 | 作用 |
|---|---|
| `preflight-readonly.sh` | 严格只读前置盘点与基线采集；支持 `--out-dir`、`--serial`、`--only B1,B8,B10`；生成 `summary.txt`、`scenarios/scenario-*.txt`、`commands.tsv` 与原始只读输出。 |
| `observe-window.sh` | 被动只读观测窗口：人工触发物理动作期间定时采集只读快照、`logcat -d -T` 增量与 `dmesg`，结束时输出 `before/`+`after/` 与 `summary.txt`。支持 `--dry-run`；不发送任何按键/触控/设置/开关/音频/sysfs 写命令。 |
| `analyze-suspend-delta.sh` | 纯本地 B8 前后快照解析器：`before/after` 对比 `suspend_stats` success/fail、`boot_id`、`hexagonrpcd`/`sensors-hal`/`fastrpc_sdsp`、`Transfer while suspended`、`wakealarm fd failed`、`rpmsg/SCM -22`。退出码 `0=PASS`、`1=FAIL`、`2=输入错误`。 |
| `RUNBOOK.md` | 中文运行手册：逐项验收步骤、量化判据、已知正常/基线噪声、红线和分批窗口安排。 |
| `baseline-inventory.md` | 2026-12-26 20:45 CST 只读实机盘点结果（附件原始输出保留在本机 `/home/qtx/s110-work/b-runbook/scenario-results/final-20261226/`）。 |

## 快速开始

```bash
# 1) 只读前置盘点（默认输出 /home/qtx/s110-work/scenario-results/<UTC 时间戳>/）
./preflight-readonly.sh

# 只展开某几个 B 项的检查段（仍采集公共基线）
./preflight-readonly.sh --only B1,B8,B10 --out-dir /home/qtx/s110-work/scenario-results/pre-b8

# 2) 先看将执行的只读 adb 命令（不访问设备）
./observe-window.sh A14-dt2w 60 --dry-run

# 3) 人工物理操作期间运行被动观测（示例：60 秒）
./observe-window.sh A14-dt2w 60 --out-dir /home/qtx/s110-work/scenario-results/a14-dt2w

# 4) B8 手动休眠/唤醒前后对比（二选一：两次 preflight 或 observe-window 生成的 before/after）
./preflight-readonly.sh --only B8 --out-dir /home/qtx/s110-work/scenario-results/b8-before
#   （用户手动休眠/唤醒，再执行 after）
./preflight-readonly.sh --only B8 --out-dir /home/qtx/s110-work/scenario-results/b8-after
./analyze-suspend-delta.sh /home/qtx/s110-work/scenario-results/b8-before \
                           /home/qtx/s110-work/scenario-results/b8-after
```

## 输出与证据归档约定

- 默认输出根：`/home/qtx/s110-work/scenario-results/`；每次预检生成独立 UTC 时间戳目录，带 `commands.tsv`（每段 UTC 时间、原始命令、rc、OK/MISSING）。
- 只把精炼摘要/结论写入归档报告；原始 `logcat-full-at-end.log`、`dmesg.log`、`samples/` 等大文件保留在本机 `/home/qtx/s110-work/`，不要整包提交 git。
- 证据级别在报告里分别标注：静态 / 设备只读 / 内核级 / Android 运行时；本工具默认只产生“设备只读 / Android 运行时”证据。

## 安全边界

- 三个脚本均只调用只读查询（`getprop`、`cat` sysfs、`ls`/`stat`/`readlink`、`dumpsys`、`settings get`、`pm list`、`logcat -d`、`dmesg`、`sha256sum`、`getenforce`、`ip addr`/`iw link`、`toybox hwclock -r`，以及 `su -c` 的只读 `cat/ls/dmesg/wc`）。
- 不存在 `setprop`/设置写入/`setenforce`/开关 Wi-Fi 或蓝牙/服务启停/驱动加载卸载/挂载/输入事件注入/音频播放/相机打开/休眠压测/日志清缓冲/sysfs 写入；`observe-window.sh` 的日志读取只用 `logcat -d` 与 `-T <时间>`。
- `b10-slpi-rediscovery-test.sh`、`b9-soak.sh`、相机相关工具均为外部受控工具，本工具包只做**路径存在性检测**，不执行其触发/负载/重启/写模式；必须遵守 `RUNBOOK.md` 的独占窗口与红线。
- 本机 `adb` 路径与设备在线状态先经 `get-state` 检查；devices 不在线时 `preflight-readonly.sh` 直接报错退出 2 并写 `summary.txt`。
