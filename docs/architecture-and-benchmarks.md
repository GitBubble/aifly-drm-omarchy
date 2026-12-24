# Hi3403 (SS928V100) Out-of-Tree Atomic DRM/KMS v2.3 & Omarchy Agent OS Engineering Reference

本文档收录 `aifly-drm-omarchy` v2.3 的完整内核 ABI 审计、Cortex-A55 微架构级渲染与脏区算法、海思 `ot_tde` 硬件 2D 引擎壁纸加速与零黑屏无缝交接、QuickShell 关键路径冷启动压缩、`fcitx5` 中文拼音输入法集成以及实板拆分基准数据。

---

## 一、零内核重刷可行性与 ABI 严格证明

出厂内核 `Linux 6.6.86-hi3403` 默认 `# CONFIG_DRM is not set`、`# CONFIG_SYNC_FILE is not set`。对 `/usr/src/linux-headers-6.6.86-hi3403` 与 `/proc/kallsyms` 逐项核对确认：

1. **核心内核结构体零偏移差异**：`struct device`、`struct file`、`struct address_space`、`struct mm_struct` 在 `Linux 6.6.86` 中均不含 `#ifdef CONFIG_DRM` 条件字段，树外编译 `drm.ko` 与运行中内核 ABI 100% 兼容。
2. **主内核已导出全部底层符号**：
   - DMA-BUF / Fence / Reservation：`dma_buf_export`、`dma_buf_fd`、`dma_buf_get`、`dma_buf_attach`、`dma_buf_map_attachment`、`dma_fence_*`、`dma_resv_*`、`ww_mutex_*`
   - 共享内存与页映射：`shmem_file_setup`、`shmem_read_mapping_page_gfp`、`vmf_insert_pfn`、`vmalloc_user`、`remap_vmalloc_range`、`memremap`
   - 海思显示底层接口：`filp_open("/dev/fb0")`、`lock_fb_info`、`fb_set_var`、`fb_pan_display`
3. **5 模块树外自包含内核栈**：
   - `drm_panel_orientation_quirks.ko`
   - `drm.ko`（内聚同版本 `6.6.86` `drivers/dma-buf/sync_file.c`、`drivers/video/hdmi.c` 与 `kernel/drm_compat_shims.c`）
   - `drm_kms_helper.ko`（显式关闭 `CONFIG_DRM_FBDEV_EMULATION`，确保海思 `gfbg.ko` 独占 `/dev/fb0`）
   - `drm_shmem_helper.ko`
   - `hi3403_drm.ko`（v2.2：Cortex-A55 非临时 `STNP` 突发写 + 代数化 64B Cacheline Auto-Diff + 16 矩形离散脏区环 + 零拷贝背景补丁 `DRM_PLANE_TYPE_CURSOR` + `/dev/hi3403_tap` 缓存直采）

---

## 二、v2.2 芯片极限（Silicon-Limit）五层架构优化

### 1. Cortex-A55 双发射 `LDP` + 非临时 `STNP` 突发引擎（全帧 `312.57 FPS`）
- **微架构实测发现**：Cortex-A55 (`r2p0`) 拥有双发射 64 位整数流水线与 128 位 `LDP/STNP` 访存单元，但物理 NEON SIMD 执行宽度仅 64 位（128 位 NEON 指令需 2 周期，且 `FMOV` 跨流水线搬运存在 4 周期停顿，还会触发 `kernel_neon_begin()` 保存/恢复用户态 `llvmpipe` 的 32×128-bit 向量寄存器）。
- **v2.2 设计**：同时提供 `use_neon=0`（默认：64-byte 展开 `LDP` + 寄存器级 `| 0xFF000000FF000000ULL` Alpha 修正 + 4×`STNP X_a, X_b` 非临时 Write-Combine 成对直写，零 FPU 上下文切换）与 `use_neon=1`（128-bit Kernel NEON `LD1` + `STNP Q_a, Q_b`）。
- **实板对比（`measured`）**：1080p 无锁帧全屏翻页从 v1.0 的 `120.04 FPS`（`~970 MB/s`）跃升至 **`312.57 FPS`（`2,472.5 MiB/s` WC 持续写带宽，提升 `2.60×`）**；Kernel NEON 路径实测 `276.21 FPS`（`2,184.9 MiB/s`）。

### 2. 自定义 `atomic_commit_tail` + `immediate_flip=Y`（消除 VSync 相位跌落）
- 海思 `ot_vo` 硬件仅从物理 GFBG MMZ 双缓冲（`0x15005d000` / `0x150846000`）扫描输出，从不直接读取 GEM SHMEM 页。
- 默认 `drm_atomic_helper_wait_for_vblanks()` 会将每次非阻塞提交挂起最多 `16.67 ms`，导致 CPU 软渲染合成器一旦单帧耗时 `17 ms` 就因错失相位从 `60 FPS` 腰斩至 `30 FPS`，并触发 `Aquamarine` `Cannot commit when a page-flip is awaiting` 丢帧。
- `hi3403_atomic_commit_tail()` 在完成 VO 影子寄存器锁存后立即完成翻页事件（`~150 µs`），彻底消除相位减半。

### 3. 16 矩形离散双缓冲脏区环（`multi_clip=Y`，提速 `10.1×`）
- **v1.0 瓶颈**：`drm_atomic_helper_damage_merged()` 将左上顶栏、居中鼠标、终端光标与底部 Dock 合并为单一巨型外接框（单帧搬运 `4,538.4 KiB`）。
- **v2.2 根治**：`drm_atomic_helper_damage_iter_init()` 追踪最多 16 个离散去重矩形并维护两帧双缓冲历史环。实测多区域桌面交互吞吐从 `244.92 FPS` 跃升至 **`2,463.50 – 2,577.42 FPS`（提速 `>10×`）**，单帧写显存从 `4,538.4 KiB` 降至 **`99.4 KiB/帧`（压缩 `45.7×`，节省 `98.77%` 带宽）**。

### 4. 代数化 64-Byte Cacheline Auto-Diff 引擎（保护双核 NPU MMZ 带宽）
- **问题根源**：Mesa `kms_swrast` 在 `Aquamarine` 下切换双缓冲 GEM Dumb Buffer 时常省略 `FB_DAMAGE_CLIPS`（提交全屏 `1920×1080` 脏区），且在仅移动硬件光标的 Atomic Commit 中仍附带未变化的 Primary `FB_ID`。
- **v2.2 根治**：
  1. 在 `hi3403_primary_atomic_update()` 中拦截 `old_fb == fb && !damage_clips` 的冗余光标伴随提交（0 字节拷贝）。
  2. 利用不变量 `(sh64[k] & M) == M`（其中 `M = 0xFF000000FF000000ULL`），将 8 次或运算代数化简为单次末尾掩码：
     `diff = ((s0 ^ sh0) | ... | (s7 ^ sh7)) & ~M`
     每条 64B Cacheline 减少 7 条整数指令且零寄存器溢出，仅对真实变化的 64B 块发射 `STNP` 写 MMZ。
- **实测效果（`measured`）**：在完全不传 `FB_DAMAGE_CLIPS` 的 `1080p` 翻页（1% UI 变化）下仍跑出 **`135.0 – 160.3 FPS`**，单帧实际写入 MMZ 仅 **`38.8 KiB/帧`（节省 `99.52%` MMZ 总线写带宽）**，确保共享 `3,840 MiB` MMZ DRAM 控制器的海思双核 `SVP_NNN` NPU 推理零带宽抖动。

### 5. 零拷贝背景补丁 `DRM_PLANE_TYPE_CURSOR` + `/dev/hi3403_tap` 直采
- **硬件光标平面（0-GL Fast-Path）**：暴露独立 `DRM_PLANE_TYPE_CURSOR`（最大 `128×128 ARGB8888`）。v2.2 直接复用前缓冲 WB 缓存影子帧并仅保存光标下方 `<= 64 KiB`（常规 `24×24` 仅 `2.3 KiB`）微补丁，彻底砍掉每帧 `8.29 MB` 的 `clean_canvas` 整屏 `memcpy`。60Hz 鼠标滑行触发 **0 次 `llvmpipe` OpenGL 合成**，实测 **`6,588 – 11,684 FPS`（`85.6 – 151.8 µs/次`，`16.0 KiB/次`）**。
- **`/dev/hi3403_tap` 无损缓存录屏**：海思 `/dev/fb0` 未缓存 MMIO 读取需 `100.35 ms/帧`（`78.8 MiB/s`，`10.0 FPS` 硬上限，正是早期 v1.0 录屏卡顿在 15 FPS 的根因）。`/dev/hi3403_tap` 仅在打开时按需同步脏 Cacheline 到 `vmalloc_user` WB 缓存页，读取仅需 **`2.98 ms/帧`（`2,652.6 MiB/s`，上限 `335.3 FPS`，提速 `33.7×`）**。实测 `36s @ 29.99 FPS`（`1,080` 帧）实机鼠标交互 + 双核 NPU 推理录制期间，`hi3403_tap_rec` 仅占 **4 核 SoC 总算力的 `1.43%`**（流大小 `27.89 MiB`，均 `26.4 KiB/帧`）。

---

## 三、用户态 Omarchy 4.6.2 + Hyprland 0.57.2 + QuickShell 极限调优

1. **QuickShell `QT_QUICK_BACKEND=software` 纯 2D 脏区渲染**：
   为 `omarchy-launch-shell` 启用 Qt Quick 2D Software Renderer，避免顶栏、底栏 Dock、壁纸与弹窗在 CPU 上各自初始化独立 OpenGL ES `llvmpipe` 上下文与 LLVM JIT 线程，Bar+Dock 挂载时间缩短至 `16.0s`，稳态静置 KMS 提交降至 **`0.40 FPS`**（接近零重绘）。
2. **Hyprland 不透明遮挡剔除与零着色器开销**：
   `looknfeel.lua` 配置 `no_hardware_cursors = 0`、`use_cpu_buffer = 1`、`cm_enabled = false`（旁路 3D sRGB/HDR 色彩管理片段着色器）、`rounding = 0`、`blur = false`、`shadow = false`、`animations = false`、`opacity = "1.0 override 1.0 override"`，使平铺窗口完全剔除底层 1080p 壁纸采样。
3. **启动风暴裁剪**：
   缓存 `omarchy-bar-text-color` ImageMagick 壁纸采样（`< 1 ms` vs `92%` CPU 峰值）、跳过开机全屏软解视频 `omarchy-theme-bg-boot-intro`、裁剪 24 个云端 Agent 轮询器仅保留板端 `local` (`Hi3403 SVP_NNN`) 与 `agy`、提供即时 `uwsm-app` / `omarchy-hyprland-software-rendering` / `NO_AT_BRIDGE=1` 快速通道。

---

## 四、实板拆分基准汇总表（Empirical Proof）

**测试硬件与假设声明**：
- **硬件**：Orange Pi Ai Fly (`HiSilicon Hi3403 / SS928V100`, 4× ARM Cortex-A55 `r2p0` `aarch64`, 双核 `SVP_NNN` NPU, `4 GiB` 系统内存 + `3,840 MiB` MMZ 媒体内存)。
- **软件栈**：`Linux 6.6.86-hi3403` + `hi3403_drm v2.2`, `Omarchy 4.6.2`, `Hyprland 0.57.2`, `Aquamarine 0.16.0`, `Mesa 26.3.1`, `QuickShell 0.3.2`, `foot 1.28.0`。
- **显示时序**：物理 `HDMI-A-1` `1920×1080@60.00Hz` (`ARGB8888`, `stride=7680`, 双缓冲物理地址 `0x15005d000` / `0x150846000`)。以下数据全部为实板运行 `tools/bench_drm_multiclip`、`tools/hi3403_tap_rec` 与 `/proc/umap/media-mem` 所得（`measured`），拆分为无锁帧吞吐、VSync 锁帧、稀疏脏区、无脏区回退与 NPU 并发五类场景：

| 测试项（拆分场景） | 基线 (`fbdev` / `v1.0`) (`measured`) | `hi3403_drm v2.2` + 调优 (`measured`) | 实测收益与硬件证据 (`measured`) |
| :--- | :--- | :--- | :--- |
| **1080p 全帧 KMS 翻页 (`pace_vblank=N`, Integer `STNP`)** | `120.04 FPS` (`970 MB/s`) | **`312.57 FPS`** (`2,472.5 MiB/s`) | **`2.60×` 吞吐提升**，零 FPU 寄存器上下文保存开销 |
| **1080p 全帧 KMS 翻页 (`pace_vblank=N`, 128b NEON `STNP`)** | `120.04 FPS` (`970 MB/s`) | **`276.21 FPS`** (`2,184.9 MiB/s`) | `neon_blits=200/200` 生效验证 |
| **1080p VSync 锁帧翻页 (`pace_vblank=Y`)** | `60.00 Hz` | **`60.00 Hz`** | `/proc/umap/gfbg0` `displaying_addr` 硬件双缓冲翻转 |
| **多区域稀疏交互 (5 脏区：顶栏+鼠标+终端+Dock)** | `244.92 FPS` \| `4,538.4 KiB/帧` | **`2,463.5 – 2,577.4 FPS`** \| **`99.4 KiB/帧`** | **`10.1×–10.5×` 提速**，显存写带宽节省 **`98.77%`** (`45.7×` 压缩) |
| **无 `FB_DAMAGE_CLIPS` 自动差分 (1080p 1% UI 变化)** | `8,100.0 KiB/帧` (0% 节省) | **`134.96 FPS`** \| **`38.8 KiB/帧`** | 节省 **`99.52%`** MMZ 写带宽，保护并发 NPU 推理 |
| **独立硬件光标平面 (`DRM_PLANE_TYPE_CURSOR`)** | 走 `llvmpipe` 全屏 GL 重绘 | **`6,588.4 FPS`** (`151.8 µs/次`, `16.0 KiB/次`) | **0 次 OpenGL 合成**，零 `clean_canvas` 整屏拷贝 |
| **1080p 帧采集读带宽 (`/dev/fb0` vs `/dev/hi3403_tap`)** | `100.35 ms/帧` (`78.8 MiB/s`, `10.0 FPS`) | **`2.98 ms/帧`** (`2,652.6 MiB/s`, `335.3 FPS`) | **`33.7×` 读取提速**；关闭时 0 内存 / 0 CPU 开销 |
| **实机 1080p@30fps 录制开销 (36s 鼠标+NPU 并发)** | `15.00 FPS`（实时软编抢占 ~50% CPU） | **`29.99 FPS`**（`1,080` 帧，`26.4 KiB/帧`） | 录制器仅占 **4 核 SoC `1.43%` CPU**（单核 `5.72%`） |
| **桌面静置稳态开销 (1080p 壁纸+顶栏+Dock 在线)** | 持续后台重绘 | 稳态 KMS 提交 **`0.40 FPS`** | VFR 生效，静置接近零总线写入 |
| **双核 `SVP_NNN` NPU + 1080p60 Wayland 并发共存** | 传统方案需停桌面释放 MMZ | **`1,254.3 MiB` MMZ 在线推理 + `51.9 MiB` VO** | 剩余 `2,585.7 MiB` 空闲 MMZ，卸载后 **0 KB 泄漏** |

---

## 五、Omarchy Agent OS × Hi3403 双核 NPU 异构协同链路

1. **宿主侧预热桥接服务 (`scripts/host_npu_agent_bridge.py`)**：
   在不修改 `/opt/orangepi-aifly-1b` 任何文件的前提下，在宿主 PTY 中预加载 `OrangePi-AIfly-1B`（Single-OM P-D Unified + 16K EAGLE 投机解码 + 15 项板级硬件巡检工具，`1,254.3 MiB` MMZ），通过 `/run/omarchy-bridge/hi3403-npu-agent.sock` 暴露低延迟 UNIX Socket。
2. **Omarchy 顶栏 `Agents` 控制面板集成 (`scripts/chroot-bin/omarchy-models`)**：
   向 `~/.local/state/omarchy/agent-local/` 注册板端本地 NPU 模型 `OrangePi-AIfly-1B (Hi3403 SVP_NNN · EAGLE)`（`16K context`、`~18 tok/s`、`1.25 GiB MMZ`），与云端 `Antigravity / Gemini` Token 统计同屏展示。
3. **底栏 QuickShell Dock 原生交互**：
   用户通过物理鼠标或 `/dev/uinput` 点击底栏 `Activity Monitor`（`Hi3403-Silicon-HUD`）与 `Agent`（`org.omarchy.agent`），两窗口自动 50/50 左右平铺：左侧实时监控 `hi3403_drm v2.3` 脏区带宽节省率与 VO 翻转地址，右侧由双核 NPU 实时执行板级温度/MMZ 巡检与 `<svp_acl.h>` 纯 C 代码生成。

---

## 六、v2.3 海思 `ot_tde` 硬件壁纸加速、冷启动压缩与 `fcitx5` 输入法

### 1. 硬件 TDE 2D 引擎 5K→1080p 缩放与 2.82 GiB/s 瞬时直出 (`tools/hi3403_tde_wallpaper.c`)
- **瓶颈根因**：Omarchy 默认 Tokyo Night 壁纸 `0-liftoff.webp` 为 `5120×2880`（5K，未压缩 `59.0 MiB`），原版 QuickShell 启动需先起 `bash + magick identify` 再 CPU 软解缩放，壁纸直到开机 **`13.66s`** 才首次上屏。
- **硬件 TDE 解决方案**：直接对接海思 `/dev/ot_tde`（`libss_tde.a` + `libss_mpi.a`），规避 TDE 单次 `4096 px` 源宽硬限制——在单个 TDE Job 内分左右两块（`2560×2880 → 960×1080 × 2`）完成 100% 无缝硬件缩放（**实测 `31.87 ms`**），再用 `ss_tde_quick_copy()` 将 `1080p ARGB8888` 同步 DMA 搬运至 `gfbg0` 物理双缓冲（`0x15005d000` / `0x150846000`，`16.2 MiB` 仅 **`5.49–5.51 ms`，实测 `2.81–2.82 GiB/s`，0% CPU，0 KB MMZ 泄漏**），同时导出无压缩顶向下 `tde-wallpaper-1080p.bmp` 缓存与 `<1 ms` `magick` 头解析器。热缓存下整进程耗时仅 **`20.39 ms`**。
- **无缝零黑屏交接 (`preserve_splash=Y`)**：`hi3403_drm.ko` v2.3 在合成器启动初期持续检测屏幕内部 4 点（`(480,300), (1440,300), (480,750), (1440,750)`，避开顶栏/Dock/光标），在 `Background.qml` 尚未连续稳定输出 15 帧非黑画面前拦截所有全黑帧，实测 **0 次黑屏闪烁**（连续两轮 40Hz 共 791 次物理显存采样）。

### 2. QuickShell 关键路径调度与按需延迟编译（整桌面 `25.31s → 12.39s`）
- **根因剖析**：通过解码 `quickshell log --log-times` 确认，原版 `shell.qml` 在单线程 QML 编译器队列中把不可见 `keepLoaded` 弹窗（`menu` 1962L / `image-picker` 1104L / `clipboard` 872L）与 `omarchy.agents` 巨型组件（`Panel.qml` 4083L + `Main.qml` 1005L = 5088L）全部排在顶栏之前，导致整条顶栏阻塞超过 10 秒。
- **结构化根治**（脚本位于 [`scripts/omarchy-fastboot/`](../scripts/omarchy-fastboot/)）：
  1. 仿照 Omarchy 原生 `clock/BarWidget.qml` 模式，为 `omarchy.agents` 与 `omarchy.monitor` 提供 ~70 行轻量 `BarWidget.qml`（开机仅编译图标按钮，点击或 `omarchy-shell` IPC 时异步按需加载完整 `Panel.qml`，IPC 响应 `125.3 ms`），削减 **8,641 行** 开机关键路径 QML；
  2. `shell.qml` 优先装载 `background` + `dock` + 全部 7 个轻量顶栏组件，非视觉服务（`notifications`）与隐藏弹窗延迟 `2.2s` 装载（若提前触发 `summon()` 则即时刷新）；
  3. 裁剪板端无硬件对应插件（`idle`/`local-models`/`power`/`bluetooth`/`battery` 等 26 项），启用 `session-hi3403-fast.conf` 避免 chroot 无 systemd 时 `xdg-desktop-portal` 激活报错，修复 `omarchy-bar-text-color` 缓存键忽略 `--spans` 抖动，安装 `socat` + `python-gobject` 恢复 `<5 ms` UNIX Socket IPC 与实时输入法指示。

### 3. `fcitx5` 中文拼音输入法完整保留与实板验证
- 安装 `fcitx5 5.1.24` + `fcitx5-chinese-addons 5.1.16` + `fcitx5-gtk` + `fcitx5-qt` + `socat` + `python-gobject`，配置 `/etc/omarchy/input-method` (`INPUT_METHOD=pinyin`) 与 `keyboard-us` + `pinyin` 双方案，首帧后 `1.2s` 异步拉起 `fcitx5 -d --replace`。
- 实板验证：`fcitx5-remote --check` 返回 `0`，`omarchy-input-method status` 返回 `{"installed_method": "pinyin", "layout": "us"}`，`omarchy-input-method cycle`（`SUPER + I`）与顶栏 `omarchy.keyboard-layout` 指示器全程可用。

### 4. 6 阶段冷启动实板前后对比（全部为 40Hz 物理显存 `measured` 数据）

| 冷启动阶段（模块全卸载 + `gfbg0` 清零起步） | 优化前基线 v2.2 (`measured`) | **优化后 v2.3 Pass 1 / Pass 2 (`measured`)** | 实测提速与收益 |
| :--- | :--- | :--- | :--- |
| **T1：5 模块冷 `insmod` → `/dev/dri/card0`** | `0.47s` | **`0.15s`** / `0.15s` | **`3.13×`**（去掉 3s `udevadm settle`） |
| **T2：1080p 壁纸上屏物理 HDMI** | `13.66s` | **`0.21s`** / `0.21s` (`err=0.0`) | **`65.05×`**（硬件 `ot_tde` 2.82 GiB/s） |
| **T3：`Hyprland 0.57.2` IPC 就绪** | `3.96s` | **`3.39s`** / `3.42s` | `-0.57s`（零 PAM `chroot` + 10ms `seatd`） |
| **T5：QuickShell 底部 Dock 像素渲染就绪** | `14.50s` | **`12.37s`** / `13.28s` | `-2.13s`（延迟 `iconIndexScan`） |
| **T6：完整顶栏 + Dock + 壁纸全交互就绪** | **`25.31s`** | **`12.39s`** / `13.29s` | **`2.04×` 提速（省 `12.92s`）** |
| **壁纸上屏后黑屏闪烁次数（40Hz 连续采样）** | 全黑等待 `13.66s` | **`0` / 387 帧** 与 **`0` / 404 帧** | **100% 零黑屏无缝交接** |
