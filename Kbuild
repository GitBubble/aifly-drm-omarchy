# SPDX-License-Identifier: GPL-2.0-only
# Out-of-tree Linux 6.6.86 DRM core + KMS/SHMEM helpers + hi3403_drm bridge

DRM_SRC := linux-6.6.86/drivers/gpu/drm

ccflags-y += \
	-I$(src)/linux-6.6.86/include \
	-I$(src)/$(DRM_SRC) \
	-DCONFIG_SYNC_FILE=1 \
	-DCONFIG_HDMI=1 \
	-DCONFIG_VIDEO_NOMODESET=1 \
	-DCONFIG_DRM_PANEL_ORIENTATION_QUIRKS_MODULE=1 \
	-DCONFIG_DRM_MODULE=1 \
	-DCONFIG_DRM_KMS_HELPER_MODULE=1 \
	-DCONFIG_DRM_GEM_SHMEM_HELPER_MODULE=1

# 1. Panel orientation quirks
obj-m += drm_panel_orientation_quirks.o
drm_panel_orientation_quirks-y := $(DRM_SRC)/drm_panel_orientation_quirks.o

# 2. Core drm.ko (bundles sync_file.o, hdmi.o, drm_compat_shims.o)
obj-m += drm.o
drm-y := \
	kernel/drm_compat_shims.o \
	linux-6.6.86/drivers/dma-buf/sync_file.o \
	linux-6.6.86/drivers/video/hdmi.o \
	$(DRM_SRC)/drm_aperture.o \
	$(DRM_SRC)/drm_atomic.o \
	$(DRM_SRC)/drm_atomic_uapi.o \
	$(DRM_SRC)/drm_auth.o \
	$(DRM_SRC)/drm_blend.o \
	$(DRM_SRC)/drm_bridge.o \
	$(DRM_SRC)/drm_cache.o \
	$(DRM_SRC)/drm_client.o \
	$(DRM_SRC)/drm_client_modeset.o \
	$(DRM_SRC)/drm_color_mgmt.o \
	$(DRM_SRC)/drm_connector.o \
	$(DRM_SRC)/drm_crtc.o \
	$(DRM_SRC)/drm_displayid.o \
	$(DRM_SRC)/drm_drv.o \
	$(DRM_SRC)/drm_dumb_buffers.o \
	$(DRM_SRC)/drm_edid.o \
	$(DRM_SRC)/drm_encoder.o \
	$(DRM_SRC)/drm_file.o \
	$(DRM_SRC)/drm_fourcc.o \
	$(DRM_SRC)/drm_framebuffer.o \
	$(DRM_SRC)/drm_gem.o \
	$(DRM_SRC)/drm_ioctl.o \
	$(DRM_SRC)/drm_lease.o \
	$(DRM_SRC)/drm_managed.o \
	$(DRM_SRC)/drm_mm.o \
	$(DRM_SRC)/drm_mode_config.o \
	$(DRM_SRC)/drm_mode_object.o \
	$(DRM_SRC)/drm_modes.o \
	$(DRM_SRC)/drm_modeset_lock.o \
	$(DRM_SRC)/drm_plane.o \
	$(DRM_SRC)/drm_prime.o \
	$(DRM_SRC)/drm_print.o \
	$(DRM_SRC)/drm_property.o \
	$(DRM_SRC)/drm_syncobj.o \
	$(DRM_SRC)/drm_sysfs.o \
	$(DRM_SRC)/drm_trace_points.o \
	$(DRM_SRC)/drm_vblank.o \
	$(DRM_SRC)/drm_vblank_work.o \
	$(DRM_SRC)/drm_vma_manager.o \
	$(DRM_SRC)/drm_gpuva_mgr.o \
	$(DRM_SRC)/drm_writeback.o \
	$(DRM_SRC)/drm_of.o \
	$(DRM_SRC)/drm_pci.o \
	$(DRM_SRC)/drm_debugfs.o \
	$(DRM_SRC)/drm_debugfs_crc.o

CFLAGS_$(DRM_SRC)/drm_trace_points.o := -I$(src)/$(DRM_SRC)

# 3. Modesetting helpers (drm_kms_helper.ko) - FBDEV emulation intentionally disabled
#    so GFBG retains exclusive ownership of /dev/fb0
obj-m += drm_kms_helper.o
drm_kms_helper-y := \
	$(DRM_SRC)/drm_atomic_helper.o \
	$(DRM_SRC)/drm_atomic_state_helper.o \
	$(DRM_SRC)/drm_bridge_connector.o \
	$(DRM_SRC)/drm_crtc_helper.o \
	$(DRM_SRC)/drm_damage_helper.o \
	$(DRM_SRC)/drm_encoder_slave.o \
	$(DRM_SRC)/drm_flip_work.o \
	$(DRM_SRC)/drm_format_helper.o \
	$(DRM_SRC)/drm_gem_atomic_helper.o \
	$(DRM_SRC)/drm_gem_framebuffer_helper.o \
	$(DRM_SRC)/drm_kms_helper_common.o \
	$(DRM_SRC)/drm_modeset_helper.o \
	$(DRM_SRC)/drm_plane_helper.o \
	$(DRM_SRC)/drm_probe_helper.o \
	$(DRM_SRC)/drm_rect.o \
	$(DRM_SRC)/drm_self_refresh_helper.o \
	$(DRM_SRC)/drm_simple_kms_helper.o

# 4. GEM SHMEM helpers (drm_shmem_helper.ko)
obj-m += drm_shmem_helper.o
drm_shmem_helper-y := \
	$(DRM_SRC)/drm_gem_shmem_helper.o

# 5. Hi3403 (SS928V100) GFBG/VO DRM/KMS bridge driver (hi3403_drm.ko)
obj-m += hi3403_drm.o
hi3403_drm-y := kernel/hi3403_drm.o
