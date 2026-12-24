<p align="center">
  <samp>hi3403_drm v2.2 · 312.6 FPS KMS | 98.8%–99.5% MMZ 写带宽节省 | 0-GL 硬件光标 | 双核 NPU 并发</samp>
</p>

<h1 align="center">aifly-drm-omarchy</h1>

<p align="center">
  <b>零内核重刷，在海思 Hi3403 上原生点亮 Omarchy Agent OS 与双核 NPU 并发桌面。</b>
  <br>
  树外 Linux 6.6.86 Atomic DRM/KMS v2.2 · 1920×1080@60Hz HDMI · Orange Pi Ai Fly (SS928V100)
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
  <img src="assets/hero_demo.gif" width="820" alt="Omarchy 4.6.2 Agent OS + Hi3403 Dual-Core SVP_NNN NPU Live Mouse Showcase">
</p>

<p align="center">
  <a href="https://github.com/GitBubble/aifly-drm-omarchy/releases/download/v2.2.0/omarchy_hi3403_live.mp4"><b>下载 1080p@30fps 实机鼠标操控 + 双核 NPU 并发演示原片 (MP4)</b></a>
</p>

```text
$ sudo ./tools/bench_drm_multiclip
[KMS TOPOLOGY] crtcs=1 connectors=1 planes=2 (Primary + Dedicated Cursor Plane)
[FULL 1080p Scalar 64b LDP/STP  ] 199 frames in 0.637s -> 312.57 FPS | 2472.5 MiB/s WC
[AUTO-DIFF 1080p (no damage clips)] 200 frames in 1.482s -> 134.96 FPS |   38.8 KiB/frame (99.52% MMZ write saved)
[SPARSE v2.0 multi_clip=Y (16-clip)] 300 frames in 0.122s -> 2463.50 FPS |   99.4 KiB/frame (98.77% saved) | 6.0 clips/frame
[HW CURSOR PLANE (0-GL FastPath)] 300 moves in 0.046s -> 6588.4 FPS (151.8 us/move) |  16.0 KiB/move | cursor_commits=300
[CAPTURE /dev/fb0        ] 10 frames read: 100.35 ms/frame |    78.8 MiB/s (max  10.0 FPS ceiling)
[CAPTURE /dev/hi3403_tap ] 40 frames read:   2.98 ms/frame |  2652.6 MiB/s (max 335.3 FPS ceiling)
```

<br>

---

## 为什么出厂内核跑不起现代 Wayland 与 Agent OS

- ✗ **出厂内核裁掉了整个 DRM 子系统**：`6.6.86-hi3403` 默认 `# CONFIG_DRM is not set`，无 `/dev/dri/card0`，Hyprland / Aquamarine / Sway 直接拒绝启动。
- ✗ **海思私有 `gfbg0` + `ot_vo` 存在 Alpha 全黑与未缓存读瓶颈**：`gfbg0` 默认 `ARGB8888` 开启 Alpha 通道（`XRGB8888` 直拷全黑），且 `/dev/fb0` `mmap` 读取仅 `78.8 MiB/s`（`10.0 FPS` 上限）。
- ✗ **全帧刷写会挤占双核 NPU 的共享 MMZ 带宽**：无硬件 3D GPU 时，`kms_swrast` 常省略脏区矩形；每帧 `8.1 MiB` 盲写会与 `SVP_NNN` 大模型推理争抢同一块 `3,840 MiB` MMZ 内存总线。
- ✓ **本项目纯树外 5 模块 + v2.2 差分加速一次根治**：不改 `/boot/uImage`、不动海思闭源 MPP 驱动，补齐完整 Atomic KMS + PRIME `dma-buf`，把日常交互与 NPU 并发时的 MMZ 写入量砍掉 **98.8%–99.5%**。

## 实测数据说话

测试硬件：Orange Pi Ai Fly (`Hi3403 / SS928V100`, 4× Cortex-A55, `HDMI-A-1 1920×1080@60Hz`, `Linux 6.6.86-hi3403`)，全部数据均为实板实测（`measured`）：

| 实板测试场景（拆分锁帧 / 无锁帧 / 并发） | 旧基线 (`fbdev` / `v1.0`) | **`hi3403_drm v2.2` + 调优** | 实测提升与硬件收益 |
| :--- | :--- | :--- | :--- |
| **1080p 全帧无锁帧翻页 (`pace_vblank=N`)** | `120.04 FPS` (`970 MB/s`) | **`312.57 FPS`** (`2,472.5 MiB/s`) | **`2.60×`**（非临时 `STNP` 成对直写） |
| **多区域稀疏交互 (顶栏+鼠标+终端+Dock)** | `244.92 FPS` / `4,538.4 KiB` | **`2,463.50 FPS`** / **`99.4 KiB`** | **`10.1×` 提速**，省 **`98.77%`** 写带宽 |
| **无脏区提交自动差分 (1080p 1% UI 变化)** | `8,100.0 KiB/帧` (全量盲写) | **`38.8 KiB/帧`** (`134.96 FPS`) | 省 **`99.52%`** MMZ 带宽，护航 NPU |
| **独立硬件光标平面 (`64×64` 60Hz 移动)** | 触发 `llvmpipe` 全屏 GL 重绘 | **`6,588.4 FPS`** (`151.8 µs/次`) | **0 次 OpenGL 合成**，仅 `16.0 KiB/次` |
| **1080p 实机采集读取与 30fps 录屏开销** | `10.0 FPS` 读上限 / `15 FPS` 成片 | **`335.3 FPS` 读上限 / `29.99 FPS`** | **`33.7×` 提速**，录制仅占 **`1.43%` CPU** |
| **双核 `SVP_NNN` NPU 16K EAGLE 并发桌面** | ✗ 需停桌面避免冲突 | **✓ `1,254.3 MiB` NPU 在线共存** | 剩余 `2,585.7 MiB` MMZ，**0 KB 泄漏** |

## 看一眼就能用

- **NPU 带宽保护默认开启**：`auto_diff=Y` 与 `multi_clip=Y` 自动跳过未变化 64B Cacheline，无需上层合成器显式传递脏区。
- **鼠标移动零 OpenGL 开销**：Hyprland 启用 `no_hardware_cursors = 0` 绑定独立 `DRM_PLANE_TYPE_CURSOR`，光标滑行不唤醒 `llvmpipe`。
- **保持 `enable_render_node=0`**：主线 DRM 禁止在 `renderD128` 上调用 `CREATE_DUMB`，仅暴露 `/dev/dri/card0` 可让 Mesa `kms_swrast` 一次点亮。
- **无损录屏走 `/dev/hi3403_tap`**：未打开时 **0 内存 / 0 CPU**；录制用 `tools/hi3403_tap_rec` 先写 `/dev/shm` 再离线编码，避免实时 `x264` 抢占算力。
- **随时无损切回原厂桌面**：执行 `sudo make unload` 即可安全卸载树外模块栈并恢复宿主 `lightdm` XFCE4 桌面。

## 快速开始

```bash
# 1. 编译树外 Linux 6.6.86 DRM 模块栈与工具，热切入 KMS 并校验 Aquamarine 能力
git clone https://github.com/GitBubble/aifly-drm-omarchy.git && cd aifly-drm-omarchy
make -j$(nproc) && sudo make check && sudo make bench

# 2. 构建独立 /opt/omarchy_rootfs (Arch aarch64 + Omarchy 4.6.2)，预热双核 NPU Agent 并点亮 HDMI 桌面
sudo make omarchy-rootfs
sudo python3 scripts/host_npu_agent_bridge.py &
sudo make start-omarchy
```

## 项目全景

```text
  Omarchy 4.6.2 (QuickShell 2D Software + Top-Bar Agents + Dock) ──┬──→ Hyprland 0.57.2 (Aquamarine)
  org.omarchy.agent ◀── UNIX Socket ── host_npu_agent_bridge.py    │     │ 0-GL Cursor + Primary Plane
                                              │                    │     ▼
  /dev/svp_npu (海思双核 SVP_NNN · AIfly-1B 16K EAGLE · 1.25 GiB)  └──→ /dev/dri/card0 (hi3403_drm v2.2)
                                              │                          │ 16-Clip + 64B AutoDiff + STNP
                                              ▼                          ▼
                                    共享 3,840 MiB MMZ ◀────── gfbg0 (0x15005d000/0x150846000) ──→ HDMI 1080p60
```

- [`kernel/hi3403_drm.c`](kernel/hi3403_drm.c) — Hi3403 GFBG/VO Atomic DRM/KMS v2.2 核心驱动（`STNP` + `Auto-Diff` + `16-Clip` + `Cursor` + `Tap`）
- [`scripts/start_omarchy_desktop.sh`](scripts/start_omarchy_desktop.sh) — 带 `--make-rslave` 机械隔离断言的 Omarchy + Hyprland 启动入口
- [`scripts/host_npu_agent_bridge.py`](scripts/host_npu_agent_bridge.py) — 板端双核 `SVP_NNN` NPU (`OrangePi-AIfly-1B`) 预热与 PTY 桥接服务
- [`tools/bench_drm_multiclip.c`](tools/bench_drm_multiclip.c) — 拆分全帧、稀疏脏区、自动差分、硬件光标与采集带宽的实板基准套件
- [`tools/hi3403_tap_rec.c`](tools/hi3403_tap_rec.c) — 基于 `/dev/hi3403_tap` 的 `< 1.5%` CPU 内存 XOR 脏跨度无损录屏器
- [`tools/uinput_ctl.c`](tools/uinput_ctl.c) — 内核 `/dev/uinput` 贝塞尔轨迹虚拟鼠标与键盘自动化控制器

## 文档与扩展

- [完整架构设计、内核 ABI 证明与实板拆分基准报告](docs/architecture-and-benchmarks.md)
- [实板 `bench_drm_multiclip` 原始测试输出](reports/hi3403_drm_v2_bench.txt)
- [前置纯内核 VO/HDMI 1080p60 保活底座 (`GitBubble/aifly-desktop-vo`)](https://github.com/GitBubble/aifly-desktop-vo)
- [1080p@30fps 实机演示视频与截图下载（Releases · 源码编译交付）](https://github.com/GitBubble/aifly-drm-omarchy/releases)
- [双协议授权与边界说明（`GPL-2.0-only` / `MIT`）](LICENSE-NOTICE.md)

<br>

---

<p align="center">
  <a href="docs/architecture-and-benchmarks.md">架构与基准报告</a> · <a href="reports/hi3403_drm_v2_bench.txt">实测日志</a> · <a href="LICENSE-NOTICE.md">双协议说明</a> · <a href="https://github.com/GitBubble/aifly-drm-omarchy/releases">Releases</a> · <a href="https://github.com/GitBubble/aifly-desktop-vo">aifly-desktop-vo</a>
</p>

<p align="center">
  <sub>GPL-2.0-only (kernel/, Kbuild) · MIT License (tools/, scripts/, docs/) · Source-Only Distribution · Empirically verified on HiSilicon Hi3403 (SS928V100)</sub>
</p>
