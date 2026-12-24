<p align="center">
  <samp>hi3403_drm v2.2 · 312.6 FPS KMS | 98.8%–99.5% MMZ 写带宽节省 | 0-GL 硬件光标 | 双核 NPU 并发</samp>
</p>

<h1 align="center">aifly-drm-omarchy</h1>

<p align="center">
  <b>零内核重刷，在海思 Hi3403 上通过树外 Linux 6.6.86 Atomic DRM/KMS 原生运行 Omarchy 4.6 与双核 NPU 并发桌面。</b>
</p>

<p align="center">
  <img src="https://img.shields.io/badge/KMS_Scanout-312.6_FPS-brightgreen?style=flat-square" alt="KMS 312.6 FPS">
  <img src="https://img.shields.io/badge/Sparse_Damage-2546.7_FPS-brightgreen?style=flat-square" alt="Sparse 2546.7 FPS">
  <img src="https://img.shields.io/badge/MMZ_BW_Saved-98.8%25--99.5%25-blue?style=flat-square" alt="MMZ BW Saved">
  <img src="https://img.shields.io/badge/Dual--Core_NPU-1.25_GiB_Online-orange?style=flat-square" alt="Dual-Core NPU">
  <img src="https://img.shields.io/badge/Kernel-6.6.86--hi3403-informational?style=flat-square" alt="Kernel 6.6.86-hi3403">
  <img src="https://img.shields.io/badge/License-GPL--2.0--only_%2F_MIT-lightgrey?style=flat-square" alt="License">
</p>

<br>

---

<p align="center">
  <img src="assets/hero_demo.gif" width="90%" alt="Omarchy 4.6.2 Agent OS 与 Hi3403 双核 SVP_NNN NPU 实机并发演示">
</p>

<p align="center">
  <a href="https://github.com/GitBubble/aifly-drm-omarchy/releases/download/v2.2.0/omarchy_hi3403_live.mp4"><b>下载完整 1080p@30fps 实机演示原片 (MP4)</b></a>
</p>

<br>

---

## Release Notes

### v2.2.1
- 切换为纯源码合规分发（移除 Release 预编译 `.ko`），补齐 `GPL-2.0-only` / `MIT` 原文、显式 `drm_trace.h` 补丁与 `scripts/check_license.py` 门禁。

### v2.2.0
- 新增 Cortex-A55 非临时 `STNP` 突发写与 `immediate_flip`，1080p 全帧翻页由 120.04 提至 `312.57 FPS`（2.60×）。
- 新增 16 矩形离散脏区环与 64B Cacheline 自动差分，MMZ 显存写带宽节省 `98.8%–99.5%`，护航 1.25 GiB 双核 NPU 并发。
- 新增零拷贝背景补丁 `DRM_PLANE_TYPE_CURSOR`（`6,588.4 FPS`，0 次 OpenGL）与 `/dev/hi3403_tap` 直采（`335.3 FPS` 上限，录屏仅占 1.43% CPU）。
- 集成 Omarchy 4.6.2 Agent OS 顶栏控制中心与 `host_npu_agent_bridge.py` 双核 NPU PTY 桥接。

### v1.0.0
- 首发树外 5 模块 Linux 6.6.86 Atomic DRM/KMS 桥接驱动（仅走主线 `/dev/fb0`，零厂商闭源头文件），原生点亮 Hyprland Wayland 桌面。

## 实板基准对比（Orange Pi Ai Fly 8 GB，measured）

| 实板测试场景 | 基线 (`fbdev` / `v1.0`) | **`hi3403_drm v2.2`** | 实测收益 |
| :--- | :--- | :--- | :--- |
| **1080p 全帧翻页 (`pace_vblank=N`)** | `120.04 FPS` (`970 MB/s`) | **`312.57 FPS`** (`2,472.5 MiB/s`) | `2.60×`（非临时 `STNP`） |
| **多区域稀疏交互 (5 脏区)** | `244.92 FPS` / `4,538.4 KiB` | **`2,463.50 FPS`** / **`99.4 KiB`** | `10.1×` 提速，省 `98.77%` 带宽 |
| **无脏区提交自动差分 (1% 变化)** | `8,100.0 KiB/帧` | **`38.8 KiB/帧`** (`134.96 FPS`) | 省 `99.52%` MMZ 写带宽 |
| **独立硬件光标 (`64×64` 移动)** | 触发 `llvmpipe` 全屏重绘 | **`6,588.4 FPS`** (`151.8 µs/次`) | 0 次 GL 合成，仅 `16.0 KiB/次` |
| **1080p 帧采集与 30fps 录屏** | `10.0 FPS` 读上限 | **`335.3 FPS` 上限 / `29.99 FPS`** | `33.7×` 提速，录屏仅占 `1.43%` CPU |
| **双核 `SVP_NNN` NPU 并发** | 需停桌面释放 MMZ | **`1,254.3 MiB` 在线共存** | 剩余 `2,585.7 MiB`，0 KB 泄漏 |

## 快速开始

```bash
# 1. 板端源码编译 5 个树外 DRM 模块栈与工具，热切入 KMS 并跑基准
git clone https://gitcode.com/ArthurBetter/aifly-drm-omarchy.git && cd aifly-drm-omarchy
make -j$(nproc) && sudo make check && sudo make bench

# 2. 构建独立 /opt/omarchy_rootfs，启动双核 NPU 桥接并点亮 Wayland 桌面
sudo make omarchy-rootfs
sudo python3 scripts/host_npu_agent_bridge.py &
sudo make start-omarchy

# 随时无损卸载树外模块并恢复原厂 lightdm 桌面
sudo make unload
```

## 项目结构

```text
Omarchy 4.6.2 (QuickShell + Dock) ──┬──→ Hyprland 0.57.2 (0-GL Cursor + Primary Plane)
org.omarchy.agent ◀── UNIX Socket   │        ▼
/dev/svp_npu (双核 NPU · 1.25 GiB)  └──→ /dev/dri/card0 (hi3403_drm v2.2: STNP + AutoDiff + 16-Clip)
        │                                    ▼
        └────────────→ 共享 3,840 MiB MMZ ◀── gfbg0 (/dev/fb0) ──→ HDMI 1080p60
```

- [`kernel/hi3403_drm.c`](kernel/hi3403_drm.c) 核心驱动 · [`scripts/start_omarchy_desktop.sh`](scripts/start_omarchy_desktop.sh) 桌面启动 · [`scripts/host_npu_agent_bridge.py`](scripts/host_npu_agent_bridge.py) NPU 桥接 · [`tools/bench_drm_multiclip.c`](tools/bench_drm_multiclip.c) 基准套件
- [完整架构与基准报告](docs/architecture-and-benchmarks.md) · [实板日志](reports/hi3403_drm_v2_bench.txt) · [双协议边界说明](LICENSE-NOTICE.md) · [前置底座 `aifly-desktop-vo`](https://gitcode.com/ArthurBetter/aifly-desktop-vo)

<br>

---

<p align="center">
  <a href="docs/architecture-and-benchmarks.md">架构与基准报告</a> · <a href="reports/hi3403_drm_v2_bench.txt">实测日志</a> · <a href="LICENSE-NOTICE.md">双协议说明</a> · <a href="https://github.com/GitBubble/aifly-drm-omarchy/releases">Releases</a>
</p>

<p align="center">
  <sub><a href="LICENSE">GPL-2.0-only</a> (<code>kernel/</code>, <code>Kbuild</code>) · <a href="LICENSES/MIT.txt">MIT License</a> (<code>tools/</code>, <code>scripts/</code>, <code>docs/</code>) · Source-Only Distribution</sub>
</p>
