# Dual Licensing Notice & Compliance Boundary

This repository uses **dual-scope licensing** aligned with Linux kernel out-of-tree driver and REUSE best practices, and is distributed in **source-only form** (no prebuilt `.ko` kernel module binaries are distributed via Releases).

## 1. License Scope by Directory

| Path | SPDX Identifier | Full License Text | Notes |
| :--- | :--- | :--- | :--- |
| `kernel/`, `Kbuild` | `GPL-2.0-only` | [`LICENSES/GPL-2.0-only.txt`](LICENSES/GPL-2.0-only.txt) (and root [`LICENSE`](LICENSE)) | Out-of-tree Linux 6.6.86 DRM/KMS bridge (`hi3403_drm.c` uses `MODULE_LICENSE("GPL v2")`, compatible with Linux `EXPORT_SYMBOL_GPL` DRM APIs). |
| `tools/`, `scripts/`, `Makefile`, `docs/`, `reports/`, `README.md` | `MIT` | [`LICENSES/MIT.txt`](LICENSES/MIT.txt) | User-space utilities, setup scripts, benchmarks, and documentation. |

## 2. Linux Kernel Syscall & Vendor Driver Boundary

- **User-Space Syscall Exception**: User-space utilities in `tools/` and `scripts/` communicate with the kernel exclusively through standard Linux system calls and `ioctl` interfaces (`/dev/dri/card0`, `/dev/hi3403_tap`, `/dev/uinput`) and do not link against kernel internals, in accordance with the Linux Kernel Syscall Note (`Linux-syscall-note`).
- **Clean-Room Vendor Separation**: `kernel/hi3403_drm.c` includes **zero** HiSilicon proprietary SDK headers and imports **zero** symbols from closed-source vendor kernel modules (`ot_*.ko`). It interacts with the board's existing framebuffer strictly through mainline Linux `fbdev` kernel interfaces (`filp_open("/dev/fb0")`, `lock_fb_info`, `fb_set_var`, `fb_pan_display`, `memremap`). No vendor `.ko` binaries or proprietary SDK files are redistributed in this repository.

## 3. Upstream Linux 6.6.86 DRM Source Build & GPL-2.0 §2(a) Notice

- This repository does not check in upstream Linux kernel source files or distribute prebuilt `.ko` binaries.
- Running `make modules` invokes `scripts/fetch_drm_core.sh`, which streams the required upstream Linux `6.6.86` DRM/DMA-BUF/HDMI source subset directly from `cdn.kernel.org` onto the user's build machine and applies [`kernel/patches/0001-drm-trace-out-of-tree-include-path.patch`](kernel/patches/0001-drm-trace-out-of-tree-include-path.patch) (updating `TRACE_INCLUDE_PATH` in `drivers/gpu/drm/drm_trace.h` for out-of-tree Kbuild compilation, documented per GPL-2.0 §2(a)).
- Running `sudo make omarchy-rootfs` downloads Arch Linux ARM and upstream Omarchy packages directly from their respective upstream mirrors onto the user's device; those third-party distributions remain governed by their own upstream licenses.
