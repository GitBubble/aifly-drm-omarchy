<p align="center">
  <samp>hi3403_drm v2.3 · 0.21s TDE 硬件壁纸 | 12.4s 冷启动桌面 | 312.6 FPS KMS | 99.5% 写带宽节省 | 双核 NPU + fcitx5 拼音</samp>
</p>

<h1 align="center">aifly-drm-omarchy</h1>

<p align="center">
  <b>零内核重刷，在海思 Hi3403 上原生点亮 Omarchy Agent OS 与双核 NPU 并发桌面。</b>
  <br>
  树外 Linux 6.6.86 Atomic DRM/KMS v2.3 · 硬件 <code>ot_tde</code> 2.82 GiB/s 瞬时上屏 · Orange Pi Ai Fly (SS928V100)
</p>

<p align="center">
  <img src="https://img.shields.io/badge/TDE_Wallpaper-0.21s_(65x)-brightgreen?style=flat-square" alt="TDE Wallpaper 0.21s">
  <img src="https://img.shields.io/badge/Cold_Desktop-12.4s_(2.0x)-brightgreen?style=flat-square" alt="Cold Desktop 12.4s">
  <img src="https://img.shields.io/badge/KMS_Scanout-312.6_FPS-brightgreen?style=flat-square" alt="KMS 312.6 FPS">
  <img src="https://img.shields.io/badge/MMZ_BW_Saved-98.8%25--99.5%25-blue?style=flat-square" alt="MMZ BW Saved">
  <img src="https://img.shields.io/badge/Dual--Core_NPU-1.25_GiB_Online-orange?style=flat-square" alt="Dual-Core NPU">
  <img src="https://img.shields.io/badge/License-GPL--2.0_%2F_MIT-lightgrey?style=flat-square" alt="License">
</p>

<br>

---

<p align="center">
  <img src="assets/hero_demo.gif" width="820" alt="Omarchy 4.6.2 Agent OS + Hi3403 Dual-Core SVP_NNN NPU Live Mouse Showcase">
</p>

<p align="center">
  <a href="https://github.com/GitBubble/aifly-drm-omarchy/releases/download/v2.2.0/omarchy_hi3403_live.mp4"><b>下载 1080p@30fps 实机鼠标操控 + 双核 NPU 并发演示原片 (MP4)</b></a>
</p>

```text
$ sudo python3 /tmp/hi3403_fastboot_bench_v3.py   # 5 .ko cold insmod + blanked GFBG0 @40Hz
  [ 0.15s] T1: /dev/dri/card0 ready (5 .ko cold insmod)                 (was  0.47s ->  3.1x)
  [ 0.21s] T2: TDE HW 1080p Wallpaper visible on HDMI! (err=0.0)        (was 13.66s -> 65.0x)
  [ 3.39s] T3: Hyprland 0.57.2 IPC socket ready                         (was  3.96s ->  1.2x)
  [12.39s] T6: FULL Top Bar + Dock + Wallpaper + fcitx5 Pinyin READY!   (was 25.31s ->  2.0x)
  black_flashes=0 / 387 samples | TDE 2-buf DMA: 5.49 ms (2.82 GiB/s) | MMZ leak: 0 KB

$ sudo ./tools/bench_drm_multiclip
[FULL 1080p Scalar 64b LDP/STP  ] 312.57 FPS | 2472.5 MiB/s WC
[AUTO-DIFF 1080p (no damage)    ] 134.96 FPS |   38.8 KiB/frame (99.52% MMZ write saved)
[SPARSE v2.0 multi_clip (16-clip)] 2463.50 FPS |  99.4 KiB/frame (98.77% saved)
[HW CURSOR PLANE (0-GL FastPath)] 6588.4 FPS (151.8 us/move) | 16.0 KiB/move
[CAPTURE /dev/hi3403_tap        ]   2.98 ms/frame | 2652.6 MiB/s (33.7x vs /dev/fb0)
```

<br>

---

## 为什么出厂内核跑不起现代 Wayland 与 Agent OS

- ✗ **出厂内核裁掉了整个 DRM 子系统**：`6.6.86-hi3403` 默认 `# CONFIG_DRM is not set`，无 `/dev/dri/card0`，Hyprland / Aquamarine 直接拒绝启动。
- ✗ **海思 `gfbg0` 存在 Alpha 全黑、未缓存读瓶颈与 25s 冷启动黑屏**：`gfbg0` 直拷 `XRGB8888` 全黑，`/dev/fb0` 读上限仅 `10.0 FPS`，且 QuickShell 启动需先软件解码 5K 壁纸并阻塞编译 8,600+ 行隐藏弹窗。
- ✗ **全帧刷写会挤占双核 NPU 共享 MMZ 带宽**：无硬件 3D GPU 时，每帧 `8.1 MiB` 盲写会与 `SVP_NNN` 推理争抢同一块 `3,840 MiB` MMZ 总线。
- ✓ **本项目树外 5 模块 + 硬件 `ot_tde` + v2.3 差分加速一次根治**：不改 `/boot/uImage`、不动海思 MPP 驱动，壁纸 **`0.21s`** 零黑屏上屏，完整桌面 **`12.39s`** 就绪，同时省下 **98.8%–99.5%** MMZ 写带宽。

## 实测数据说话

测试硬件：Orange Pi Ai Fly (`Hi3403 / SS928V100`, 4× Cortex-A55, `HDMI-A-1 1920×1080@60Hz`, `Linux 6.6.86-hi3403`)，全部数据均为实板实测（`measured`）：

| 实板测试场景（冷启动 / 渲染 / 并发） | 旧基线 (`fbdev` / `v1.0` / `v2.2`) | **`hi3403_drm v2.3` + TDE 加速** | 实测提升与硬件收益 |
| :--- | :--- | :--- | :--- |
| **冷启动壁纸上屏 HDMI (硬件 `ot_tde`)** | `13.66s` (CPU 软解 5K WebP) | **`0.21s`** (`5.49 ms` DMA, `2.82 GiB/s`) | **`65.0×` 提速**，全程 **0 次黑屏闪烁** |
| **冷启动完整桌面 (顶栏+Dock+壁纸+拼音)** | `25.31s` (未压缩基线) | **`12.39s`** (Pass 1) / `13.29s` (Pass 2) | **`2.04×` 提速（省 `12.92s`）**，`fcitx5` 在线 |
| **1080p 全帧无锁帧翻页 (`pace_vblank=N`)** | `120.04 FPS` (`970 MB/s`) | **`312.57 FPS`** (`2,472.5 MiB/s`) | **`2.60×`**（非临时 `STNP` 成对直写） |
| **多区域稀疏交互 (顶栏+鼠标+终端+Dock)** | `244.92 FPS` / `4,538.4 KiB` | **`2,463.50 FPS`** / **`99.4 KiB`** | **`10.1×` 提速**，省 **`98.77%`** 写带宽 |
| **无脏区提交自动差分 (1080p 1% UI 变化)** | `8,100.0 KiB/帧` (全量盲写) | **`38.8 KiB/帧`** (`134.96 FPS`) | 省 **`99.52%`** MMZ 带宽，护航 NPU |
| **独立硬件光标平面 (`64×64` 60Hz 移动)** | 触发 `llvmpipe` 全屏 GL 重绘 | **`6,588.4 FPS`** (`151.8 µs/次`) | **0 次 OpenGL 合成**，仅 `16.0 KiB/次` |
| **双核 `SVP_NNN` NPU 16K EAGLE 并发桌面** | ✗ 需停桌面避免冲突 | **✓ `1,254.3 MiB` NPU 在线共存** | 剩余 `2,585.7 MiB` MMZ，**0 KB 泄漏** |

## 看一眼就能用

- **硬件 TDE 瞬时壁纸与零黑屏交接**：`tools/hi3403_tde_wallpaper` 在 0.21s 内以 `2.82 GiB/s` 直写双缓冲 `gfbg0`，`preserve_splash=Y` 拦截启动黑帧直到合成器稳定接管。
- **按需延迟加载 + 保留中文输入法**：`omarchy.agents` / `monitor` / `clock` 顶栏按钮瞬时上屏、弹窗点击时异步加载；完整保留 `fcitx5` 中文拼音（`SUPER + I` 切换）。
- **NPU 带宽保护与 0-GL 硬件光标默认开启**：`auto_diff=Y` + `multi_clip=Y` 自动跳过未变 64B Cacheline，鼠标移动走独立 `DRM_PLANE_TYPE_CURSOR`。
- **保持 `enable_render_node=0`**：仅暴露 `/dev/dri/card0` 让 Mesa `kms_swrast` 合法调用 `CREATE_DUMB`；执行 `sudo make unload` 随时无损切回宿主 `lightdm` 桌面。

## 快速开始

```bash
# 1. 编译树外 Linux 6.6.86 DRM 模块栈与硬件 TDE/基准工具，热切入 KMS 并校验能力
git clone https://github.com/GitBubble/aifly-drm-omarchy.git && cd aifly-drm-omarchy
make -j$(nproc) && sudo make check && sudo make bench

# 2. 构建 /opt/omarchy_rootfs (Arch aarch64 + Omarchy 4.6.2 + fcitx5 拼音 + 快速启动补丁) 并点亮桌面
sudo make omarchy-rootfs
sudo python3 scripts/host_npu_agent_bridge.py &
sudo make start-omarchy
```

## 项目全景

```text
  tools/hi3403_tde_wallpaper (/dev/ot_tde · 2.82 GiB/s 2-buf DMA) ───────────────────┐ 0.21s 零黑屏
  Omarchy 4.6.2 (QuickShell FastBoot + Lazy Panels + fcitx5 Pinyin) ─→ Hyprland 0.57 │
  org.omarchy.agent ◀── UNIX Socket ── host_npu_agent_bridge.py        │ 0-GL Cursor ▼
  /dev/svp_npu (海思双核 SVP_NNN · AIfly-1B 16K EAGLE · 1.25 GiB) ──→ /dev/dri/card0 (hi3403_drm v2.3)
                                               │                        │ STNP + AutoDiff + SplashGuard
                                               ▼                        ▼
                                     共享 3,840 MiB MMZ ◀───── gfbg0 (0x15005d000/0x150846000) ─→ HDMI 1080p60
```

- [`kernel/hi3403_drm.c`](kernel/hi3403_drm.c) — Hi3403 Atomic DRM/KMS v2.3 驱动（`STNP` + `Auto-Diff` + `16-Clip` + `Cursor` + `preserve_splash` + `Tap`）
- [`tools/hi3403_tde_wallpaper.c`](tools/hi3403_tde_wallpaper.c) — 海思 `/dev/ot_tde` 硬件 5K→1080p 分块缩放与 `2.82 GiB/s` `gfbg0` 双缓冲直出器
- [`scripts/omarchy-fastboot/apply_fastboot_patches.py`](scripts/omarchy-fastboot/apply_fastboot_patches.py) — QuickShell 关键路径调度、按需弹窗 `BarWidget` 与快速 D-Bus 补丁器
- [`scripts/start_omarchy_desktop.sh`](scripts/start_omarchy_desktop.sh) — 带 `ot_tde` 瞬时上屏、`--make-rslave` 隔离与 `fcitx5` 环境的启动入口
- [`scripts/host_npu_agent_bridge.py`](scripts/host_npu_agent_bridge.py) — 板端双核 `SVP_NNN` NPU (`OrangePi-AIfly-1B`) 预热与 PTY 桥接服务
- [`tools/bench_drm_multiclip.c`](tools/bench_drm_multiclip.c) — 全帧、稀疏脏区、自动差分、硬件光标与采集带宽实板基准套件

## 文档与扩展

- [完整架构设计、TDE 加速原理与冷启动/渲染实板基准报告](docs/architecture-and-benchmarks.md)
- [v2.3 冷启动 6 阶段与硬件 `ot_tde` 实板原始报告](reports/hi3403_startup_tde_bench.txt)
- [v2.2 驱动渲染 `bench_drm_multiclip` 实板原始输出](reports/hi3403_drm_v2_bench.txt)
- [前置纯内核 VO/HDMI 1080p60 保活底座 (`GitBubble/aifly-desktop-vo`)](https://github.com/GitBubble/aifly-desktop-vo)
- [预编译 `6.6.86-hi3403` `.ko` 模块包与 1080p@30fps 实机演示视频下载](https://github.com/GitBubble/aifly-drm-omarchy/releases)

<br>

---

<p align="center">
  <a href="docs/architecture-and-benchmarks.md">架构与基准报告</a> · <a href="reports/hi3403_startup_tde_bench.txt">冷启动实测</a> · <a href="reports/hi3403_drm_v2_bench.txt">渲染实测</a> · <a href="https://github.com/GitBubble/aifly-drm-omarchy/releases">Releases</a>
</p>

<p align="center">
  <sub>GPL-2.0-only (kernel/, Kbuild) · MIT License (tools/, scripts/, docs/) · Empirically verified on HiSilicon Hi3403 (SS928V100)</sub>
</p>
