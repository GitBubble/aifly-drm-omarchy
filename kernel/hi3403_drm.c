// SPDX-License-Identifier: GPL-2.0
/*
 * hi3403_drm.c - Atomic DRM/KMS bridge driver for HiSilicon SS928V100 (Hi3403)
 *
 * Wraps the vendor GFBG / OT_VO MMZ scanout framebuffer (/dev/fb0) as a
 * standard Linux Atomic KMS + GEM SHMEM + PRIME (dma-buf) DRM device on
 * platform_bus, enabling Mesa GBM/EGL (kms_swrast) and modern Wayland
 * compositors (Weston, Sway, Hyprland/Aquamarine) on local HDMI output.
 */

#include <linux/atomic.h>
#include <linux/dma-buf.h>
#include <linux/dma-fence.h>
#include <linux/dma-mapping.h>
#include <linux/fb.h>
#include <linux/fs.h>
#include <linux/hrtimer.h>
#include <linux/io.h>
#include <linux/iosys-map.h>
#include <linux/kernel.h>
#include <linux/ktime.h>
#include <linux/mm.h>
#include <linux/module.h>
#include <linux/mutex.h>
#include <linux/platform_device.h>

#include <drm/drm_atomic.h>
#include <drm/drm_atomic_helper.h>
#include <drm/drm_connector.h>
#include <drm/drm_crtc.h>
#include <drm/drm_crtc_helper.h>
#include <drm/drm_damage_helper.h>
#include <drm/drm_drv.h>
#include <drm/drm_encoder.h>
#include <drm/drm_file.h>
#include <drm/drm_format_helper.h>
#include <drm/drm_fourcc.h>
#include <drm/drm_framebuffer.h>
#include <drm/drm_gem_atomic_helper.h>
#include <drm/drm_gem_framebuffer_helper.h>
#include <drm/drm_gem_shmem_helper.h>
#include <drm/drm_ioctl.h>
#include <drm/drm_managed.h>
#include <drm/drm_modeset_helper_vtables.h>
#include <drm/drm_plane.h>
#include <drm/drm_plane_helper.h>
#include <drm/drm_probe_helper.h>
#include <drm/drm_rect.h>
#include <drm/drm_vblank.h>

#define DRIVER_NAME	"hi3403_drm"
#define DRIVER_DESC	"Hi3403 (SS928V100) GFBG/VO Atomic DRM/KMS Bridge"
#define DRIVER_DATE	"20261224"
#define DRIVER_MAJOR	1
#define DRIVER_MINOR	0

static char *fb_path = "/dev/fb0";
module_param(fb_path, charp, 0444);
MODULE_PARM_DESC(fb_path, "Backing GFBG fbdev device path (default: /dev/fb0)");

static bool double_buffer = true;
module_param(double_buffer, bool, 0644);
MODULE_PARM_DESC(double_buffer, "Enable GFBG tear-free hardware double buffering if VRAM permits");

static bool pace_vblank = true;
module_param(pace_vblank, bool, 0644);
MODULE_PARM_DESC(pace_vblank, "Pace pageflip events to 60Hz VBlank hrtimer (0 = uncapped benchmark)");

static bool force_opaque = true;
module_param(force_opaque, bool, 0644);
MODULE_PARM_DESC(force_opaque, "Force alpha=0xFF on primary plane scanout for GFBG ARGB8888 layer");

static bool enable_render_node = false;
module_param(enable_render_node, bool, 0444);
MODULE_PARM_DESC(enable_render_node, "Expose /dev/dri/renderD128 (keep false for Mesa kms_swrast dumb-buffer ioctls)");

static unsigned long frames_blitted;
module_param(frames_blitted, ulong, 0444);
MODULE_PARM_DESC(frames_blitted, "Total DRM atomic frames scanned out to GFBG");

static unsigned long bytes_blitted;
module_param(bytes_blitted, ulong, 0444);
MODULE_PARM_DESC(bytes_blitted, "Total pixel bytes blitted to GFBG MMZ scanout");

MODULE_IMPORT_NS(DMA_BUF);

struct hi3403_drm_device {
	struct drm_device dev;
	struct drm_plane primary_plane;
	struct drm_crtc crtc;
	struct drm_encoder encoder;
	struct drm_connector connector;
	struct drm_display_mode mode;

	struct file *fb_filp;
	struct fb_info *fbi;
	struct fb_var_screeninfo orig_var;
	bool orig_var_saved;

	phys_addr_t smem_phys;
	size_t smem_map_len;
	void *vram_vaddr;
	bool vram_is_iomem;

	u32 width;
	u32 height;
	u32 stride;
	u32 frame_bytes;

	bool hw_double_buf;
	u32 back_buf_idx;
	struct drm_rect prev_damage;
	bool prev_damage_valid;
	struct mutex scanout_lock;

	struct hrtimer vblank_timer;
	ktime_t vblank_period;
};

static inline struct hi3403_drm_device *to_hi3403_drm(struct drm_device *dev)
{
	return container_of(dev, struct hi3403_drm_device, dev);
}

/*
 * Fast 64-bit write-combining line copy into GFBG ARGB8888 MMZ scanout.
 * GFBG layer_0 evaluates per-pixel alpha in ARGB8888 mode (0x00RRGGBB hides
 * pixels!), so XRGB8888 (and opaque primary plane ARGB8888) must set top byte
 * to 0xFF. Doing `val64 | 0xFF000000FF000000ULL` processes 2 pixels per store
 * at full ARM64 Write-Combine memory bandwidth.
 */
static void hi3403_blit_rect_32(u8 *dst_base, u32 dst_stride,
				const u8 *src_base, u32 src_stride,
				const struct drm_rect *r, bool set_opaque_alpha)
{
	const u32 x = r->x1;
	const u32 w = drm_rect_width(r);
	const u32 h = drm_rect_height(r);
	const u64 alpha_mask64 = set_opaque_alpha ? 0xFF000000FF000000ULL : 0ULL;
	const u32 alpha_mask32 = set_opaque_alpha ? 0xFF000000U : 0U;
	u32 y;

	if (!w || !h)
		return;

	for (y = r->y1; y < (u32)r->y2; y++) {
		u32 *d32 = (u32 *)(dst_base + y * dst_stride) + x;
		const u32 *s32 = (const u32 *)(src_base + y * src_stride) + x;
		u32 rem = w;

		if (((uintptr_t)d32 & 7) && rem) {
			WRITE_ONCE(*d32, (*s32) | alpha_mask32);
			d32++;
			s32++;
			rem--;
		}

		{
			u64 *d64 = (u64 *)d32;
			const u64 *s64 = (const u64 *)s32;
			u32 pairs = rem >> 1;

			while (pairs >= 4) {
				WRITE_ONCE(d64[0], s64[0] | alpha_mask64);
				WRITE_ONCE(d64[1], s64[1] | alpha_mask64);
				WRITE_ONCE(d64[2], s64[2] | alpha_mask64);
				WRITE_ONCE(d64[3], s64[3] | alpha_mask64);
				d64 += 4;
				s64 += 4;
				pairs -= 4;
			}
			while (pairs--) {
				WRITE_ONCE(*d64, (*s64) | alpha_mask64);
				d64++;
				s64++;
			}
			d32 = (u32 *)d64;
			s32 = (const u32 *)s64;
		}

		if (rem & 1)
			WRITE_ONCE(*d32, (*s32) | alpha_mask32);
	}
}

static void hi3403_rect_union(struct drm_rect *dst, const struct drm_rect *a,
			      const struct drm_rect *b)
{
	dst->x1 = min(a->x1, b->x1);
	dst->y1 = min(a->y1, b->y1);
	dst->x2 = max(a->x2, b->x2);
	dst->y2 = max(a->y2, b->y2);
}

/*
 * 60 Hz VBlank hrtimer (active only while DRM core requests vblank IRQs)
 */
static enum hrtimer_restart hi3403_vblank_timer_fn(struct hrtimer *timer)
{
	struct hi3403_drm_device *hdev =
		container_of(timer, struct hi3403_drm_device, vblank_timer);
	bool fence_cookie = dma_fence_begin_signalling();

	hrtimer_forward_now(&hdev->vblank_timer, hdev->vblank_period);
	drm_crtc_handle_vblank(&hdev->crtc);

	dma_fence_end_signalling(fence_cookie);
	return HRTIMER_RESTART;
}

static int hi3403_crtc_enable_vblank(struct drm_crtc *crtc)
{
	struct hi3403_drm_device *hdev = to_hi3403_drm(crtc->dev);

	hrtimer_start(&hdev->vblank_timer, hdev->vblank_period, HRTIMER_MODE_REL);
	return 0;
}

static void hi3403_crtc_disable_vblank(struct drm_crtc *crtc)
{
	struct hi3403_drm_device *hdev = to_hi3403_drm(crtc->dev);

	/*
	 * Called with dev->vblank_time_lock held by DRM core; use
	 * hrtimer_try_to_cancel here to avoid deadlock with timer callback,
	 * and synchronize cleanly via hrtimer_cancel on CRTC disable / remove.
	 */
	hrtimer_try_to_cancel(&hdev->vblank_timer);
}

/*
 * Primary Plane
 */
static const u32 hi3403_formats[] = {
	DRM_FORMAT_XRGB8888,
	DRM_FORMAT_ARGB8888,
};

static const u64 hi3403_format_modifiers[] = {
	DRM_FORMAT_MOD_LINEAR,
	DRM_FORMAT_MOD_INVALID
};

static bool hi3403_plane_format_mod_supported(struct drm_plane *plane,
					      u32 format, u64 modifier)
{
	if (modifier != DRM_FORMAT_MOD_LINEAR)
		return false;

	return format == DRM_FORMAT_XRGB8888 || format == DRM_FORMAT_ARGB8888;
}

static void hi3403_plane_atomic_update(struct drm_plane *plane,
				       struct drm_atomic_state *state)
{
	struct drm_plane_state *plane_state =
		drm_atomic_get_new_plane_state(state, plane);
	struct drm_plane_state *old_plane_state =
		drm_atomic_get_old_plane_state(state, plane);
	struct drm_shadow_plane_state *shadow_state =
		to_drm_shadow_plane_state(plane_state);
	struct drm_framebuffer *fb = plane_state->fb;
	struct hi3403_drm_device *hdev = to_hi3403_drm(plane->dev);
	struct drm_rect screen_clip, cur_damage, copy_rect;
	const u8 *src_vaddr;
	bool set_opaque;
	int ret, idx;

	if (!fb || !plane_state->visible)
		return;

	src_vaddr = shadow_state->data[0].vaddr;
	if (!src_vaddr)
		return;

	if (!drm_atomic_helper_damage_merged(old_plane_state, plane_state, &cur_damage))
		return;

	screen_clip.x1 = 0;
	screen_clip.y1 = 0;
	screen_clip.x2 = hdev->width;
	screen_clip.y2 = hdev->height;

	if (!drm_rect_intersect(&cur_damage, &screen_clip))
		return;

	ret = drm_gem_fb_begin_cpu_access(fb, DMA_FROM_DEVICE);
	if (ret)
		return;

	if (!drm_dev_enter(&hdev->dev, &idx))
		goto out_end_cpu;

	set_opaque = (fb->format->format == DRM_FORMAT_XRGB8888) || force_opaque;

	mutex_lock(&hdev->scanout_lock);

	if (hdev->hw_double_buf && double_buffer) {
		u32 target_idx = hdev->back_buf_idx & 1;
		u8 *dst_buf = (u8 *)hdev->vram_vaddr + (size_t)target_idx * hdev->frame_bytes;
		struct fb_var_screeninfo pan_var;
		int pan_ret;

		if (hdev->prev_damage_valid)
			hi3403_rect_union(&copy_rect, &cur_damage, &hdev->prev_damage);
		else
			copy_rect = screen_clip;

		drm_rect_intersect(&copy_rect, &screen_clip);

		hi3403_blit_rect_32(dst_buf, hdev->stride,
				    src_vaddr, fb->pitches[0],
				    &copy_rect, set_opaque);
		/* Ensure WC buffers drain before VO register flip */
		wmb();

		lock_fb_info(hdev->fbi);
		pan_var = hdev->fbi->var;
		pan_var.xoffset = 0;
		pan_var.yoffset = target_idx * hdev->height;
		pan_ret = fb_pan_display(hdev->fbi, &pan_var);
		unlock_fb_info(hdev->fbi);

		if (pan_ret == 0) {
			hdev->prev_damage = cur_damage;
			hdev->prev_damage_valid = true;
			hdev->back_buf_idx = target_idx ^ 1;
		} else {
			/* Fallback cleanly to front buffer 0 if pan unsupported */
			hdev->hw_double_buf = false;
			if (target_idx != 0) {
				hi3403_blit_rect_32((u8 *)hdev->vram_vaddr, hdev->stride,
						    src_vaddr, fb->pitches[0],
						    &screen_clip, set_opaque);
				wmb();
			}
		}
	} else {
		copy_rect = cur_damage;
		hi3403_blit_rect_32((u8 *)hdev->vram_vaddr, hdev->stride,
				    src_vaddr, fb->pitches[0],
				    &copy_rect, set_opaque);
		wmb();
	}

	WRITE_ONCE(frames_blitted, READ_ONCE(frames_blitted) + 1);
	WRITE_ONCE(bytes_blitted, READ_ONCE(bytes_blitted) +
		   (unsigned long)drm_rect_width(&copy_rect) *
		   (unsigned long)drm_rect_height(&copy_rect) * 4UL);

	mutex_unlock(&hdev->scanout_lock);

	drm_dev_exit(idx);
out_end_cpu:
	drm_gem_fb_end_cpu_access(fb, DMA_FROM_DEVICE);
}

static void hi3403_plane_atomic_disable(struct drm_plane *plane,
					struct drm_atomic_state *state)
{
	struct hi3403_drm_device *hdev = to_hi3403_drm(plane->dev);
	int idx;

	if (!drm_dev_enter(&hdev->dev, &idx))
		return;

	mutex_lock(&hdev->scanout_lock);
	memset(hdev->vram_vaddr, 0, hdev->frame_bytes);
	wmb();
	mutex_unlock(&hdev->scanout_lock);

	drm_dev_exit(idx);
}

static const struct drm_plane_helper_funcs hi3403_plane_helper_funcs = {
	DRM_GEM_SHADOW_PLANE_HELPER_FUNCS,
	.atomic_check = drm_plane_helper_atomic_check,
	.atomic_update = hi3403_plane_atomic_update,
	.atomic_disable = hi3403_plane_atomic_disable,
};

static const struct drm_plane_funcs hi3403_plane_funcs = {
	.update_plane = drm_atomic_helper_update_plane,
	.disable_plane = drm_atomic_helper_disable_plane,
	.destroy = drm_plane_cleanup,
	.format_mod_supported = hi3403_plane_format_mod_supported,
	DRM_GEM_SHADOW_PLANE_FUNCS,
};

/*
 * CRTC
 */
static enum drm_mode_status hi3403_crtc_mode_valid(struct drm_crtc *crtc,
						   const struct drm_display_mode *mode)
{
	struct hi3403_drm_device *hdev = to_hi3403_drm(crtc->dev);

	return drm_crtc_helper_mode_valid_fixed(crtc, mode, &hdev->mode);
}

static void hi3403_crtc_atomic_enable(struct drm_crtc *crtc,
				      struct drm_atomic_state *state)
{
	drm_crtc_vblank_on(crtc);
}

static void hi3403_crtc_atomic_disable(struct drm_crtc *crtc,
				       struct drm_atomic_state *state)
{
	struct hi3403_drm_device *hdev = to_hi3403_drm(crtc->dev);

	drm_crtc_vblank_off(crtc);
	hrtimer_cancel(&hdev->vblank_timer);
}

static void hi3403_crtc_atomic_flush(struct drm_crtc *crtc,
				     struct drm_atomic_state *state)
{
	struct drm_pending_vblank_event *event = crtc->state->event;

	if (!event)
		return;

	crtc->state->event = NULL;

	spin_lock_irq(&crtc->dev->event_lock);
	if (READ_ONCE(pace_vblank) && drm_crtc_vblank_get(crtc) == 0)
		drm_crtc_arm_vblank_event(crtc, event);
	else
		drm_crtc_send_vblank_event(crtc, event);
	spin_unlock_irq(&crtc->dev->event_lock);
}

static const struct drm_crtc_helper_funcs hi3403_crtc_helper_funcs = {
	.mode_valid = hi3403_crtc_mode_valid,
	.atomic_check = drm_crtc_helper_atomic_check,
	.atomic_flush = hi3403_crtc_atomic_flush,
	.atomic_enable = hi3403_crtc_atomic_enable,
	.atomic_disable = hi3403_crtc_atomic_disable,
};

static const struct drm_crtc_funcs hi3403_crtc_funcs = {
	.reset = drm_atomic_helper_crtc_reset,
	.destroy = drm_crtc_cleanup,
	.set_config = drm_atomic_helper_set_config,
	.page_flip = drm_atomic_helper_page_flip,
	.atomic_duplicate_state = drm_atomic_helper_crtc_duplicate_state,
	.atomic_destroy_state = drm_atomic_helper_crtc_destroy_state,
	.enable_vblank = hi3403_crtc_enable_vblank,
	.disable_vblank = hi3403_crtc_disable_vblank,
};

/*
 * Encoder & Connector (HDMI-A-1)
 */
static const struct drm_encoder_funcs hi3403_encoder_funcs = {
	.destroy = drm_encoder_cleanup,
};

static int hi3403_connector_get_modes(struct drm_connector *connector)
{
	struct hi3403_drm_device *hdev = to_hi3403_drm(connector->dev);

	return drm_connector_helper_get_modes_fixed(connector, &hdev->mode);
}

static const struct drm_connector_helper_funcs hi3403_connector_helper_funcs = {
	.get_modes = hi3403_connector_get_modes,
};

static const struct drm_connector_funcs hi3403_connector_funcs = {
	.reset = drm_atomic_helper_connector_reset,
	.fill_modes = drm_helper_probe_single_connector_modes,
	.destroy = drm_connector_cleanup,
	.atomic_duplicate_state = drm_atomic_helper_connector_duplicate_state,
	.atomic_destroy_state = drm_atomic_helper_connector_destroy_state,
};

static const struct drm_mode_config_funcs hi3403_mode_config_funcs = {
	.fb_create = drm_gem_fb_create_with_dirty,
	.atomic_check = drm_atomic_helper_check,
	.atomic_commit = drm_atomic_helper_commit,
};

static const struct drm_mode_config_helper_funcs hi3403_mode_config_helpers = {
	.atomic_commit_tail = drm_atomic_helper_commit_tail,
};

/*
 * DRM Driver definition
 */
DEFINE_DRM_GEM_FOPS(hi3403_drm_fops);

static struct drm_driver hi3403_drm_driver = {
	DRM_GEM_SHMEM_DRIVER_OPS,
	.name			= DRIVER_NAME,
	.desc			= DRIVER_DESC,
	.date			= DRIVER_DATE,
	.major			= DRIVER_MAJOR,
	.minor			= DRIVER_MINOR,
	.driver_features	= DRIVER_ATOMIC | DRIVER_GEM | DRIVER_MODESET | DRIVER_RENDER,
	.fops			= &hi3403_drm_fops,
};

/*
 * Bind / Unbind GFBG /dev/fb0 backing scanout
 */
static int hi3403_bind_gfbg(struct hi3403_drm_device *hdev)
{
	struct file *filp;
	struct fb_info *fbi;
	size_t map_len;

	filp = filp_open(fb_path, O_RDWR, 0);
	if (IS_ERR(filp)) {
		dev_err(hdev->dev.dev, "Failed to open %s: %ld\n",
			fb_path, PTR_ERR(filp));
		return PTR_ERR(filp);
	}

	fbi = filp->private_data;
	if (!fbi || !fbi->fix.smem_start || !fbi->fix.smem_len) {
		dev_err(hdev->dev.dev, "%s has invalid fb_info or smem\n", fb_path);
		filp_close(filp, NULL);
		return -EINVAL;
	}

	if (fbi->var.bits_per_pixel != 32) {
		dev_err(hdev->dev.dev, "%s bpp=%u unsupported (expected 32bpp ARGB8888)\n",
			fb_path, fbi->var.bits_per_pixel);
		filp_close(filp, NULL);
		return -EINVAL;
	}

	hdev->fb_filp = filp;
	hdev->fbi = fbi;
	hdev->width = fbi->var.xres ? fbi->var.xres : 1920;
	hdev->height = fbi->var.yres ? fbi->var.yres : 1080;
	hdev->stride = fbi->fix.line_length ? fbi->fix.line_length : (hdev->width * 4);
	hdev->frame_bytes = hdev->stride * hdev->height;
	hdev->smem_phys = fbi->fix.smem_start;

	if (fbi->fix.smem_len < hdev->frame_bytes) {
		dev_err(hdev->dev.dev, "GFBG smem_len (%u) < frame_bytes (%u)\n",
			fbi->fix.smem_len, hdev->frame_bytes);
		filp_close(filp, NULL);
		hdev->fb_filp = NULL;
		return -ENOSPC;
	}

	/* Try configuring GFBG for 2x vertical virtual resolution (double buffer) */
	lock_fb_info(fbi);
	hdev->orig_var = fbi->var;
	hdev->orig_var_saved = true;

	if (double_buffer && fbi->fix.smem_len >= (size_t)hdev->frame_bytes * 2) {
		struct fb_var_screeninfo new_var = fbi->var;

		new_var.xres_virtual = hdev->width;
		new_var.yres_virtual = hdev->height * 2;
		new_var.xoffset = 0;
		new_var.yoffset = 0;
		new_var.activate = FB_ACTIVATE_NOW;

		if (fb_set_var(fbi, &new_var) == 0 &&
		    fbi->var.yres_virtual >= hdev->height * 2) {
			hdev->hw_double_buf = true;
			hdev->back_buf_idx = 1;
		}
	}
	unlock_fb_info(fbi);

	map_len = hdev->hw_double_buf ? ((size_t)hdev->frame_bytes * 2) : hdev->frame_bytes;
	hdev->smem_map_len = map_len;

	hdev->vram_vaddr = memremap(hdev->smem_phys, map_len, MEMREMAP_WC);
	if (!hdev->vram_vaddr) {
		void __iomem *io = ioremap_wc(hdev->smem_phys, map_len);

		if (!io) {
			dev_err(hdev->dev.dev, "Failed to map GFBG MMZ 0x%llx (%zu bytes)\n",
				(unsigned long long)hdev->smem_phys, map_len);
			if (hdev->orig_var_saved) {
				lock_fb_info(fbi);
				fb_set_var(fbi, &hdev->orig_var);
				unlock_fb_info(fbi);
			}
			filp_close(filp, NULL);
			hdev->fb_filp = NULL;
			return -ENOMEM;
		}
		hdev->vram_vaddr = (__force void *)io;
		hdev->vram_is_iomem = true;
	}

	dev_info(hdev->dev.dev,
		 "Bound to GFBG '%s' (%s): %ux%u stride=%u phys=0x%llx map=%zuKB double_buf=%d\n",
		 fbi->fix.id, fb_path, hdev->width, hdev->height, hdev->stride,
		 (unsigned long long)hdev->smem_phys, map_len >> 10,
		 hdev->hw_double_buf);
	return 0;
}

static void hi3403_unbind_gfbg(struct hi3403_drm_device *hdev)
{
	if (hdev->vram_vaddr) {
		if (hdev->vram_is_iomem)
			iounmap((__force void __iomem *)hdev->vram_vaddr);
		else
			memunmap(hdev->vram_vaddr);
		hdev->vram_vaddr = NULL;
	}

	if (hdev->fbi && hdev->orig_var_saved) {
		lock_fb_info(hdev->fbi);
		hdev->orig_var.xoffset = 0;
		hdev->orig_var.yoffset = 0;
		hdev->orig_var.activate = FB_ACTIVATE_NOW;
		fb_set_var(hdev->fbi, &hdev->orig_var);
		unlock_fb_info(hdev->fbi);
		hdev->orig_var_saved = false;
	}

	if (hdev->fb_filp) {
		filp_close(hdev->fb_filp, NULL);
		hdev->fb_filp = NULL;
		hdev->fbi = NULL;
	}
}

/*
 * Platform Driver Probe / Remove
 */
static int hi3403_drm_probe(struct platform_device *pdev)
{
	struct hi3403_drm_device *hdev;
	struct drm_device *dev;
	unsigned int width_mm, height_mm;
	int ret;

	ret = dma_coerce_mask_and_coherent(&pdev->dev, DMA_BIT_MASK(64));
	if (ret)
		return ret;

	if (!enable_render_node)
		hi3403_drm_driver.driver_features &= ~DRIVER_RENDER;

	hdev = devm_drm_dev_alloc(&pdev->dev, &hi3403_drm_driver,
				  struct hi3403_drm_device, dev);
	if (IS_ERR(hdev))
		return PTR_ERR(hdev);

	dev = &hdev->dev;
	platform_set_drvdata(pdev, hdev);
	mutex_init(&hdev->scanout_lock);

	hrtimer_init(&hdev->vblank_timer, CLOCK_MONOTONIC, HRTIMER_MODE_REL);
	hdev->vblank_timer.function = hi3403_vblank_timer_fn;
	hdev->vblank_period = ns_to_ktime(NSEC_PER_SEC / 60);

	ret = hi3403_bind_gfbg(hdev);
	if (ret)
		return ret;

	width_mm = DRM_MODE_RES_MM(hdev->width, 96ul);
	height_mm = DRM_MODE_RES_MM(hdev->height, 96ul);
	{
		const struct drm_display_mode fixed_mode = {
			DRM_MODE_INIT(60, hdev->width, hdev->height, width_mm, height_mm)
		};
		hdev->mode = fixed_mode;
	}

	ret = drmm_mode_config_init(dev);
	if (ret)
		goto err_unbind;

	dev->mode_config.min_width = hdev->width;
	dev->mode_config.max_width = max_t(u32, hdev->width, DRM_SHADOW_PLANE_MAX_WIDTH);
	dev->mode_config.min_height = hdev->height;
	dev->mode_config.max_height = max_t(u32, hdev->height, DRM_SHADOW_PLANE_MAX_HEIGHT);
	dev->mode_config.preferred_depth = 24;
	dev->mode_config.prefer_shadow = 0;
	dev->mode_config.cursor_width = 64;
	dev->mode_config.cursor_height = 64;
	dev->mode_config.funcs = &hi3403_mode_config_funcs;
	dev->mode_config.helper_private = &hi3403_mode_config_helpers;

	ret = drm_universal_plane_init(dev, &hdev->primary_plane, 0,
				       &hi3403_plane_funcs,
				       hi3403_formats, ARRAY_SIZE(hi3403_formats),
				       hi3403_format_modifiers,
				       DRM_PLANE_TYPE_PRIMARY, NULL);
	if (ret)
		goto err_unbind;

	drm_plane_helper_add(&hdev->primary_plane, &hi3403_plane_helper_funcs);
	drm_plane_enable_fb_damage_clips(&hdev->primary_plane);

	ret = drm_crtc_init_with_planes(dev, &hdev->crtc, &hdev->primary_plane,
					NULL, &hi3403_crtc_funcs, NULL);
	if (ret)
		goto err_unbind;

	drm_crtc_helper_add(&hdev->crtc, &hi3403_crtc_helper_funcs);

	ret = drm_encoder_init(dev, &hdev->encoder, &hi3403_encoder_funcs,
			       DRM_MODE_ENCODER_TMDS, NULL);
	if (ret)
		goto err_unbind;
	hdev->encoder.possible_crtcs = drm_crtc_mask(&hdev->crtc);

	ret = drm_connector_init(dev, &hdev->connector, &hi3403_connector_funcs,
				 DRM_MODE_CONNECTOR_HDMIA);
	if (ret)
		goto err_unbind;
	drm_connector_helper_add(&hdev->connector, &hi3403_connector_helper_funcs);
	ret = drm_connector_attach_encoder(&hdev->connector, &hdev->encoder);
	if (ret)
		goto err_unbind;

	ret = drm_vblank_init(dev, 1);
	if (ret)
		goto err_unbind;

	drm_mode_config_reset(dev);

	/* Pre-populate connector status & 1920x1080@60 mode before registration */
	mutex_lock(&dev->mode_config.mutex);
	hdev->connector.funcs->fill_modes(&hdev->connector,
					  dev->mode_config.max_width,
					  dev->mode_config.max_height);
	mutex_unlock(&dev->mode_config.mutex);

	ret = drm_dev_register(dev, 0);
	if (ret)
		goto err_unbind;

	dev_info(&pdev->dev, "Registered /dev/dri/card%d (%ux%u@60Hz HDMI-A-1)\n",
		 dev->primary->index, hdev->width, hdev->height);
	return 0;

err_unbind:
	hrtimer_cancel(&hdev->vblank_timer);
	hi3403_unbind_gfbg(hdev);
	return ret;
}

static int hi3403_drm_remove(struct platform_device *pdev)
{
	struct hi3403_drm_device *hdev = platform_get_drvdata(pdev);

	drm_dev_unplug(&hdev->dev);
	drm_atomic_helper_shutdown(&hdev->dev);
	hrtimer_cancel(&hdev->vblank_timer);
	hi3403_unbind_gfbg(hdev);
	return 0;
}

static struct platform_driver hi3403_drm_platform_driver = {
	.probe		= hi3403_drm_probe,
	.remove		= hi3403_drm_remove,
	.driver		= {
		.name	= DRIVER_NAME,
	},
};

static struct platform_device *hi3403_pdev;

static int __init hi3403_drm_init(void)
{
	int ret;

	ret = platform_driver_register(&hi3403_drm_platform_driver);
	if (ret)
		return ret;

	hi3403_pdev = platform_device_register_simple(DRIVER_NAME, -1, NULL, 0);
	if (IS_ERR(hi3403_pdev)) {
		ret = PTR_ERR(hi3403_pdev);
		platform_driver_unregister(&hi3403_drm_platform_driver);
		return ret;
	}

	return 0;
}

static void __exit hi3403_drm_exit(void)
{
	platform_device_unregister(hi3403_pdev);
	platform_driver_unregister(&hi3403_drm_platform_driver);
}

module_init(hi3403_drm_init);
module_exit(hi3403_drm_exit);

MODULE_AUTHOR("Antigravity");
MODULE_DESCRIPTION(DRIVER_DESC);
MODULE_LICENSE("GPL");
