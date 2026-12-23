# aifly-drm-omarchy

**Out-of-Tree Linux 6.6.86 Atomic DRM/KMS Bridge + Official Omarchy 4.6 (`aarch64`) / Hyprland Wayland Desktop for Orange Pi Ai Fly (HiSilicon Hi3403 / SS928V100)**

在不重刷 `/boot/uImage` 内核镜像、不破坏海思 SVP_NNN / NNN NPU 并发推理环境的前提下，为 **Orange Pi Ai Fly (`Hi3403` / `SS928V100`)** 补齐完整的树外 **Linux 6.6.86 Atomic DRM/KMS + GEM SHMEM + PRIME (`dma-buf`)** 内核模块栈与 **`hi3403_drm.ko`** 桥接驱动，在物理 `HDMI 1080p60` 输出上原生点亮 **Mesa GBM/EGL (`OpenGL ES 3.2`)**、**Sway / Weston** 以及 **官方 Omarchy 4.6.2 (`aarch64`) + Hyprland 0.57.2 + QuickShell** 现代 Wayland 平铺桌面。

> **前置姊妹项目**：本项目构建在 [`GitBubble/aifly-desktop-vo`](https://github.com/GitBubble/aifly-desktop-vo) 纯内核 VO/HDMI/GFBG 保活架构之上，全程保持**桌面显示与海思双核 NPU 推理零冲突并发共存**。

![Omarchy 4.6.2 + Hyprland 0.57.2 Live on Hi3403 Atomic DRM/KMS](assets/omarchy-showcase.gif)

* **[下载 1080p 高清实机录屏 MP4 (`omarchy_hi3403_live.mp4`)](https://github.com/GitBubble/aifly-drm-omarchy/releases/download/v1.0.0/omarchy_hi3403_live.mp4)**（或见仓库 [`assets/omarchy_hi3403_live.mp4`](assets/omarchy_hi3403_live.mp4)）

| 初始桌面（Tokyo Night 壁纸 + QuickShell + Dock） | `fastfetch` + `btop` 50/50 动态平铺分屏 | 工作区 2 `Omarchy Neovim` (LazyVim) |
| :---: | :---: | :---: |
| ![Clean Desktop](assets/omarchy_desktop_clean.png) | ![Tiled Dashboard](assets/omarchy_desktop_tiled.png) | ![Neovim Workspace 2](assets/omarchy_desktop_nvim.png) |

---

## 一、背景与解决的核心痛点

Orange Pi Ai Fly (`SS928V100` / `Hi3403`) 是一颗面向视觉与边缘 AI 推理的 4× Cortex-A55 SoC，在运行现代 Linux Wayland 桌面栈（如 Hyprland / Omarchy / Sway）时存在两道底层阻断：

1. **BSP 内核未启用 DRM/KMS 子系统**：出厂内核 `6.6.86-hi3403` 中 `# CONFIG_DRM is not set`、`# CONFIG_SYNC_FILE is not set`，系统中不存在 `/dev/dri/card0`。原厂桌面只能依赖 Xorg 回退到传统 `fbdev_drv.so` 往 `/dev/fb0` 刷写，无法运行任何强制要求 KMS / Atomic Flip / `dma-buf` 的现代 Wayland 混成器（如 Hyprland / Aquamarine）。
2. **显示链路为海思专有 `ot_vo` + `ot_hdmi` + `gfbg`**：芯片无 3D Shader GPU，物理 HDMI 扫描输出由海思 MMZ 连续物理显存（`0x15005d000`，`32,400 KiB`）驱动，缺乏标准 Linux `drm_device` / `CRTC` / `Plane` / `Connector` 抽象。

本项目通过**零内核重刷**的纯树外模块方案彻底打通上述链路：
* 验证确认 `6.6.86-hi3403` 核心结构体（`struct device` / `struct file` / `struct mm_struct`）对 `CONFIG_DRM` **零 ABI 差异**，且内核已导出 `dma_buf_*`、`dma_fence_*`、`ww_mutex_*`、`shmem_file_setup`、`vmf_insert_pfn`、`fb_set_var`、`fb_pan_display`、`memremap`。
* 树外构建同版本 Linux `6.6.86` 的 `drm.ko`（内嵌 `sync_file` 与 `hdmi`）+ `drm_kms_helper.ko` + `drm_shmem_helper.ko` + 自研 **`hi3403_drm.ko`**，直接复用 `gfbg0` 的双缓冲物理显存并在硬件 VO 寄存器级实现无撕裂翻转。

---

## 二、系统架构

```text
+-----------------------------------------------------------------------------------+
| 用户态 Wayland 桌面栈 (宿主直接运行 或 /opt/omarchy_rootfs 独立 Arch aarch64 容器) |
|                                                                                   |
|   Omarchy 4.6.2 (aarch64)  |  Hyprland 0.57.2 (Aquamarine 0.16)  |  QuickShell    |
|   Sway (pixman / gles2)    |  kmscube / foot / btop / Neovim     |  seatd         |
|                                       |                                           |
|             Mesa 26.3 / 23.2 GBM + EGL (kms_swrast / llvmpipe 128-bit NEON)       |
+---------------------------------------|-------------------------------------------+
                                        | /dev/dri/card0 (Atomic KMS + PRIME dma-buf)
+---------------------------------------v-------------------------------------------+
| 树外 Linux 6.6.86 DRM/KMS 模块栈 (无需重刷 /boot/uImage)                           |
|                                                                                   |
|   hi3403_drm.ko (platform_bus, XR24/AR24 Linear, 60Hz hrtimer VBlank)             |
|     |- 2-Frame Damage Union Ring (cur_damage U prev_damage 局部脏区合并)           |
|     |- 64-bit Write-Combine (MEMREMAP_WC) + Alpha 0xFF 寄存器级修正               |
|     |- drm_kms_helper.ko + drm_shmem_helper.ko + drm.ko (sync_file + hdmi)        |
+---------------------------------------|-------------------------------------------+
                                        | fb_set_var(1920x2160) + fb_pan_display
+---------------------------------------v-------------------------------------------+
| 海思底层硬件显示与 NPU 并发层 (由 aifly-desktop-vo 守护保活)                       |
|                                                                                   |
|   gfbg.ko (/dev/fb0, MMZ 0x15005d000 / 0x150846000 硬件双缓冲)                     |
|     -> ot_vo.ko (DHD0 1080P60) -> ot_hdmi.ko -> 物理 HDMI 1920x1080@60Hz          |
|   [并行不干扰] ot_svp_npu.ko / NNN / SVP_NNN 推理任务共享其余 ~3.8 GiB MMZ         |
+-----------------------------------------------------------------------------------+
```

---

## 三、实板实测性能基准（Empirical Benchmarks）

**测试平台**：Orange Pi Ai Fly eMMC (`SS928V100` / `Hi3403`, 4× ARM Cortex-A55 `aarch64`), `Linux 6.6.86-hi3403`, 输出 `1920×1080@60.00Hz` (`HDMI-A-1`, `ARGB8888`, `stride=7680`), 全部指标均为实板实测（`measured`）：

| 测试场景（拆分锁帧 / 无锁帧 / 冷启动与稳态） | 实测结果 (`measured`) | 内核与硬件寄存器证据 (`measured`) |
| :--- | :--- | :--- |
| **1. Aquamarine / wlroots / libdrm 能力校验** (`tools/verify_caps`) | **100% 通过** (`drmGetDevices2=1` `DRM_BUS_PLATFORM`, `PRIME=0x3`, `IN_FORMATS=XR24/AR24 LINEAR`, `ATOMIC=OK`) | `/sys/class/drm/card0-HDMI-A-1` `connected`, `1920x1080@60Hz` |
| **2. KMS 全屏翻页（60Hz VSync 锁帧，`pace_vblank=Y`）** | **`60.00 Hz`**（3s 扫描 `179` 帧，总搬运 `1.48 GB`） | `/proc/umap/gfbg0` VO `displaying_addr` 在 `0x15005d000` / `0x150846000` 间硬件翻转 |
| **3. KMS 全屏翻页极限吞吐（无锁帧，`pace_vblank=N`）** | **`120.04 Hz`**（3s 扫描 `351` 帧，持续 WC 显存带宽 **`~970 MB/s`**） | `frames_blitted` 增量 `351`，零撕裂、零丢帧 |
| **4. `kmscube` 1080p 3D OpenGL ES 3.2（无锁帧，`pace_vblank=N`）** | **`59.25 – 61.75 FPS`** (`248 frames in 4.016s`, `llvmpipe` 128-bit NEON) | 物理显存采样确认 2,500+ 种 3D 光照渐变色落盘 |
| **5. `Sway` Wayland (`WLR_RENDERER=pixman` 2D) + `foot` 90 帧重绘** | 平均单帧仅搬运 **`1,265 KiB/帧`**（相比 1080p 全帧 `8,100 KiB` **节省 84.4% 带宽**） | `FB_DAMAGE_CLIPS` + 双缓冲脏区环生效 |
| **6. `Sway` Wayland (`WLR_RENDERER=gles2` 3D) — JIT 预热后稳态 + `foot`** | 稳态 `4.62s` 输出 `131` 帧；单帧仅搬运 **`955 KiB/帧`**（**节省 88.2% 带宽**） | `EGL_EXT_swap_buffers_with_damage` 生效；后台 NPU (`ot_irq`) 并发零异常 |
| **7. 官方 `Omarchy 4.6.2` + `Hyprland 0.57.2` + `QuickShell 0.3.2`** | `1920×1080@60Hz` 完整渲染壁纸、顶栏、Dock、`fastfetch`、`btop` 与 `LazyVim` | 独立 rootfs 总占用 `5.5 GiB`，一键脚本无损切回原 `lightdm` 桌面 |

---

## 四、底层工程排坑记录（Key Engineering Insights）

1. **`gfbg` `ARGB8888` 像素级 Alpha 透明黑屏陷阱**
   海思 `gfbg0` 默认开启像素级 Alpha 混合（`alpha_en=ON`），像素格式为 `ARGB8888`（`0x00RRGGBB` 代表全透明隐藏）。而 DRM 标准 `DRM_FORMAT_XRGB8888` (`XR24`) 高 8 位固定为 `0x00`，若直接按字节拷贝进显存会导致 HDMI 全黑。`hi3403_drm.c` 在 64 位 Write-Combine 搬运循环中直接执行寄存器级 `val64 | 0xFF000000FF000000ULL`，每次写操作同时处理 2 个像素，零额外内存带宽开销彻底解决透明问题。
2. **`renderD128` 与 `DRM_IOCTL_MODE_CREATE_DUMB` 权限边界**
   Linux DRM 核心 (`drm_ioctl.c`) 中 `DRM_IOCTL_MODE_CREATE_DUMB` 未标记 `DRM_RENDER_ALLOW`。若驱动暴露 `DRIVER_RENDER` (`renderD128`)，`wlroots` 与 Aquamarine 会优先打开 `renderD128` 初始化 GBM，导致 Mesa `kms_swrast` 分配 Dumb Buffer 时收到 `-EACCES`。对齐主线 `vkms` / `simpledrm` 默认关闭 `renderD128`（仅暴露 `platform_bus` 上的 `/dev/dri/card0`）并不设全局 `MESA_LOADER_DRIVER_OVERRIDE`（让 Mesa 26.3 自动为 GBM 选 `kms_swrast`、为 `EGL_PLATFORM_SURFACELESS_MESA` 选 `swrast`），`pixman`、`gles2` 与 `Aquamarine` 全部一次点亮。
3. **双缓冲脏区并集环（2-Frame Damage Union Ring）**
   单纯开启硬件双缓冲翻页（`yoffset = 0 / 1080`）时，若仅向后备缓冲拷贝当前帧脏区，上一帧发生过变化但本帧未变化的区域在旧后备缓冲中会滞后一帧。`hi3403_drm.c` 维护 `copy_rect = cur_damage ∪ prev_damage`，在保证硬件 `fb_pan_display` 绝对无撕裂的同时，将终端/编辑器日常交互的显存写入量削减了 **84%–88%**。
4. **跨发行版容器 `seatd` GID 对齐与 `--make-rslave` 挂载隔离**
   宿主 Ubuntu 22.04 中 `video` 组为 `GID 44`，而 Arch Linux ARM 中 `video` 组为 `GID 983`。`bootstrap_omarchy_rootfs.sh` 自动在容器内建立 `GID 44` 映射组打通 `/run/seatd.sock` 与 `/dev/dri/card0` 非特权访问；`start_omarchy_desktop.sh` 机械化强制 `--make-rslave` 并通过 `findmnt` 断言校验，防止卸载 chroot `/dev` 时因共享子树传播误卸宿主 `/dev/pts`。

---

## 五、目录结构

```text
aifly-drm-omarchy/
├── Makefile                            # 拉取 6.6.86 DRM 源码、编译 .ko、校验、打包入口
├── Kbuild                              # 树外统一构建 (drm + kms_helper + shmem_helper + hi3403_drm)
├── LICENSE                             # GPL-2.0-only (kernel/) & MIT (scripts/, tools/)
├── README.md                           # 项目文档
├── kernel/
│   ├── hi3403_drm.c                    # Hi3403 GFBG/VO Atomic DRM/KMS + 2-Frame Damage Ring 桥接驱动
│   └── drm_compat_shims.c              # 树外 6.6.86 DRM 核心符号兼容垫片
├── tools/
│   ├── verify_caps.c                   # Aquamarine / wlroots / libdrm 能力机械化校验工具
│   └── grab_gfbg_stream.c              # 跟随 GFBG 硬件 yoffset 的双缓冲帧流采集工具
├── scripts/
│   ├── fetch_drm_core.sh               # 按版本流式拉取 Linux 6.6.86 DRM/DMA-BUF 源码并打补丁
│   ├── load_drm.sh                     # 热切入 DRM/KMS 模式（保留 aifly-desktop-vo 与 NPU 并发）
│   ├── unload_drm.sh                   # 热卸载模块栈并无损切回原 lightdm Xorg 桌面
│   ├── bootstrap_omarchy_rootfs.sh     # 一键构建 /opt/omarchy_rootfs (Arch aarch64 + 官方 Omarchy 4.6)
│   └── start_omarchy_desktop.sh        # 一键启动完整 Omarchy + Hyprland HDMI 桌面（含挂载隔离断言）
└── assets/
    ├── omarchy-showcase.gif            # README 首屏动图预览
    ├── omarchy_hi3403_live.mp4         # 1920x1080 H.264 完整实机五幕演示视频
    └── omarchy_desktop_*.png           # 1080p 原生无损桌面与分屏实测截图
```

---

## 六、快速上手

### 1. 前置条件
* 硬件：Orange Pi Ai Fly (`Hi3403` / `SS928V100`, 内核 `6.6.86-hi3403`)
* 建议已启用 [`aifly-desktop-vo`](https://github.com/GitBubble/aifly-desktop-vo) 服务维持底层 VO DHD0 / HDMI 1080P60 时序
* 已安装板端配套内核头文件包 `linux-headers-current-hi3403` 及 `libdrm-dev`、`seatd`

### 2. 编译（或直接使用 Release 预编译 `.ko` 包）并验证 DRM/KMS

```bash
git clone https://github.com/GitBubble/aifly-drm-omarchy.git
cd aifly-drm-omarchy

# 自动拉取 Linux 6.6.86 DRM 核心源码并编译 5 个 .ko 模块与校验工具
make -j$(nproc)

# 热切入 DRM/KMS 并运行 Aquamarine/wlroots 能力审计
sudo make check
```

运行时可通过 sysfs 动态调整锁帧策略或读取内核扫描输出计数：

```bash
# 关闭 60Hz VBlank 锁帧以跑无上限基准测试 (如 kmscube / modetest -v)
echo N | sudo tee /sys/module/hi3403_drm/parameters/pace_vblank

# 查看累计送显帧数与实际脏区搬运字节数
cat /sys/module/hi3403_drm/parameters/frames_blitted
cat /sys/module/hi3403_drm/parameters/bytes_blitted
```

### 3. 一键部署并启动官方 Omarchy (`aarch64`) + Hyprland 桌面

```bash
# 在 /opt/omarchy_rootfs 构建独立 Arch aarch64 + 官方 Omarchy 4.6 环境（零宿主污染）
sudo make omarchy-rootfs

# 在本地 HDMI (1920x1080@60Hz) 启动完整 Omarchy + Hyprland 桌面
sudo make start-omarchy

# 退出后随时一键无损切回原厂 Ubuntu lightdm XFCE4 桌面
sudo make unload
```

---

## 七、许可证

* `kernel/` 与 `Kbuild`：**GPL-2.0-only**
* `scripts/`、`tools/` 与文档：**MIT License**
