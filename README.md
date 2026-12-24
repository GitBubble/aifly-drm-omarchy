<p align="center">
  <samp>hi3403_drm v2.3 · 0.21s 硬件 TDE 壁纸 | 12.4s 冷启动桌面 | 312.6 FPS KMS | 99.5% 写带宽节省 | 双核 NPU + fcitx5 拼音</samp>
</p>

<h1 align="center">aifly-drm-omarchy</h1>

<p align="center">
  <b>零内核重刷，在海思 Hi3403 上通过树外 Linux 6.6.86 Atomic DRM/KMS 与硬件 <code>ot_tde</code> 原生运行 Omarchy 4.6 及双核 NPU 并发桌面。</b>
</p>

<p align="center">
  <img src="https://img.shields.io/badge/TDE_Wallpaper-0.21s_(65x)-brightgreen?style=flat-square" alt="TDE Wallpaper 0.21s">
  <img src="https://img.shields.io/badge/Cold_Desktop-12.4s_(2.0x)-brightgreen?style=flat-square" alt="Cold Desktop 12.4s">
  <img src="https://img.shields.io/badge/KMS_Scanout-312.6_FPS-brightgreen?style=flat-square" alt="KMS 312.6 FPS">
  <img src="https://img.shields.io/badge/MMZ_BW_Saved-98.8%25--99.5%25-blue?style=flat-square" alt="MMZ BW Saved">
  <img src="https://img.shields.io/badge/Dual--Core_NPU-1.25_GiB_Online-orange?style=flat-square" alt="Dual-Core NPU">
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

### v2.3.0
- 新增硬件 `ot_tde` 壁纸工具（`5.49 ms` / `2.82 GiB/s` DMA）与 `preserve_splash=Y`，壁纸上屏 `13.66s → 0.21s`（65.0×，0 黑屏）。
- 新增 QuickShell 关键路径调度与按需延迟弹窗（减 8,641 行开机 QML），冷启动完整桌面 `25.31s → 12.39s`（2.04×）。
- 保留并实测 `fcitx5` 中文拼音输入法（`fcitx5-chinese-addons` + `socat` + `python-gobject` + `SUPER + I` 切换）。

### v2.2.1
- 切换为纯源码合规分发（移除 Release 预编译 `.ko`），补齐 `GPL-2.0-only` / `MIT` 原文、显式 `drm_trace.h` 补丁与 `scripts/check_license.py` 门禁。

### v2.2.0
- 新增非临时 `STNP` 突发写与 `immediate_flip`（`312.57 FPS`，2.60×），16 矩形脏区环与 64B Auto-Diff 省 `98.8%–99.5%` 带宽。
- 新增零拷贝 `DRM_PLANE_TYPE_CURSOR`（`6,588.4 FPS`，0-GL）与 `/dev/hi3403_tap` 直采（`335.3 FPS`），集成 Omarchy 4.6.2 与双核 NPU 桥接。

### v1.0.0
- 首发树外 5 模块 Linux 6.6.86 Atomic DRM/KMS 桥接驱动（仅走主线 `/dev/fb0`，零厂商闭源头文件），原生点亮 Hyprland Wayland 桌面。

## 实板基准对比（Orange Pi Ai Fly 8 GB，measured）

| 实板测试场景 | 基线 (`fbdev` / `v1.0` / `v2.2`) | **`hi3403_drm v2.3` + TDE** | 实测收益 |
| :--- | :--- | :--- | :--- |
| **冷启动壁纸上屏 HDMI (`ot_tde`)** | `13.66s` (CPU 软解 5K WebP) | **`0.21s`** (`5.49 ms` DMA) | **`65.0×` 提速**，`2.82 GiB/s`，**0 黑屏** |
| **冷启动完整桌面 (顶栏+Dock+拼音)** | `25.31s` (未压缩基线) | **`12.39s`** / `13.29s` | **`2.04×` 提速（省 `12.92s`）**，`fcitx5` 在线 |
| **1080p 全帧翻页 (`pace_vblank=N`)** | `120.04 FPS` (`970 MB/s`) | **`312.57 FPS`** (`2,472.5 MiB/s`) | `2.60×`（非临时 `STNP`） |
| **多区域稀疏交互 (5 脏区)** | `244.92 FPS` / `4,538.4 KiB` | **`2,463.50 FPS`** / **`99.4 KiB`** | `10.1×` 提速，省 `98.77%` 带宽 |
| **无脏区提交自动差分 (1% 变化)** | `8,100.0 KiB/帧` | **`38.8 KiB/帧`** (`134.96 FPS`) | 省 `99.52%` MMZ 写带宽 |
| **独立硬件光标 (`64×64` 移动)** | 触发 `llvmpipe` 全屏重绘 | **`6,588.4 FPS`** (`151.8 µs/次`) | 0 次 GL 合成，仅 `16.0 KiB/次` |
| **双核 `SVP_NNN` NPU 并发** | 需停桌面释放 MMZ | **`1,254.3 MiB` 在线共存** | 剩余 `2,585.7 MiB`，0 KB 泄漏 |

## 快速开始

```bash
# 1. 板端源码编译 5 个树外 DRM 模块栈与硬件 TDE/基准工具，热切入 KMS 并跑基准
git clone https://gitcode.com/ArthurBetter/aifly-drm-omarchy.git && cd aifly-drm-omarchy
make -j$(nproc) && sudo make check && sudo make bench

# 2. 构建独立 /opt/omarchy_rootfs (含 fcitx5 中文拼音与快速启动补丁)，启动 NPU 桥接并点亮桌面
sudo make omarchy-rootfs
sudo python3 scripts/host_npu_agent_bridge.py &
sudo make start-omarchy

# 随时无损卸载树外模块并恢复原厂 lightdm 桌面
sudo make unload
```

## 项目结构

```text
tools/hi3403_tde_wallpaper (/dev/ot_tde · 2.82 GiB/s) ───────────────────────┐ 0.21s 零黑屏
Omarchy 4.6.2 (QuickShell FastBoot + fcitx5 Pinyin) ─→ Hyprland 0.57 (0-GL)  │
org.omarchy.agent ◀── UNIX Socket ── host_npu_agent_bridge.py                ▼
/dev/svp_npu (双核 NPU · 1.25 GiB) ──→ /dev/dri/card0 (hi3403_drm v2.3: STNP + AutoDiff + Splash)
        │                                    ▼
        └────────────→ 共享 3,840 MiB MMZ ◀── gfbg0 (/dev/fb0) ──→ HDMI 1080p60
```

- [`kernel/hi3403_drm.c`](kernel/hi3403_drm.c) 核心驱动 · [`tools/hi3403_tde_wallpaper.c`](tools/hi3403_tde_wallpaper.c) TDE 壁纸直出 · [`scripts/omarchy-fastboot/`](scripts/omarchy-fastboot/) 快速启动补丁 · [`scripts/start_omarchy_desktop.sh`](scripts/start_omarchy_desktop.sh) 桌面启动
- [完整架构与基准报告](docs/architecture-and-benchmarks.md) · [冷启动与 TDE 实测日志](reports/hi3403_startup_tde_bench.txt) · [渲染实测日志](reports/hi3403_drm_v2_bench.txt) · [双协议边界说明](LICENSE-NOTICE.md)

<br>

---

<p align="center">
  <a href="docs/architecture-and-benchmarks.md">架构与基准报告</a> · <a href="reports/hi3403_startup_tde_bench.txt">冷启动实测</a> · <a href="reports/hi3403_drm_v2_bench.txt">渲染实测</a> · <a href="LICENSE-NOTICE.md">双协议说明</a> · <a href="https://github.com/GitBubble/aifly-drm-omarchy/releases">Releases</a>
</p>

<p align="center">
  <sub><a href="LICENSE">GPL-2.0-only</a> (<code>kernel/</code>, <code>Kbuild</code>) · <a href="LICENSES/MIT.txt">MIT License</a> (<code>tools/</code>, <code>scripts/</code>, <code>docs/</code>) · Source-Only Distribution</sub>
</p>
