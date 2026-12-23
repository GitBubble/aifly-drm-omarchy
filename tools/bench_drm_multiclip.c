// SPDX-License-Identifier: MIT
/*
 * bench_drm_multiclip.c - Empirical Silicon Benchmark Suite for hi3403_drm v2.0:
 *  1) Async page-flip 1080p full-frame throughput: Scalar LDP/STP vs 128-bit Kernel NEON STNP
 *  2) Multi-region sparse desktop damage: v1.0 merged bbox (multi_clip=N) vs v2.0 16-clip ring (multi_clip=Y)
 *  3) Dedicated DRM_PLANE_TYPE_CURSOR fast-path mouse glide (0 compositor OpenGL passes)
 *  4) Live capture read bandwidth: legacy /dev/fb0 uncached MMIO vs /dev/hi3403_tap WB-cached RAM
 */
#define _GNU_SOURCE
#include <errno.h>
#include <fcntl.h>
#include <linux/fb.h>
#include <poll.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/mman.h>
#include <time.h>
#include <unistd.h>
#include <xf86drm.h>
#include <xf86drmMode.h>

static uint64_t now_ns(void)
{
	struct timespec ts;
	clock_gettime(CLOCK_MONOTONIC, &ts);
	return (uint64_t)ts.tv_sec * 1000000000ULL + (uint64_t)ts.tv_nsec;
}

static unsigned long read_sysfs_ul(const char *name)
{
	char path[128], buf[64];
	snprintf(path, sizeof(path), "/sys/module/hi3403_drm/parameters/%s", name);
	int fd = open(path, O_RDONLY);
	if (fd < 0)
		return 0;
	ssize_t n = read(fd, buf, sizeof(buf) - 1);
	close(fd);
	if (n <= 0)
		return 0;
	buf[n] = '\0';
	return strtoul(buf, NULL, 10);
}

static void write_sysfs_str(const char *name, const char *val)
{
	char path[128];
	snprintf(path, sizeof(path), "/sys/module/hi3403_drm/parameters/%s", name);
	int fd = open(path, O_WRONLY);
	if (fd >= 0) {
		ssize_t unused = write(fd, val, strlen(val));
		(void)unused;
		close(fd);
	}
}

static uint32_t find_prop_id(int fd, uint32_t obj_id, uint32_t obj_type, const char *name)
{
	drmModeObjectPropertiesPtr props = drmModeObjectGetProperties(fd, obj_id, obj_type);
	if (!props)
		return 0;
	uint32_t id = 0;
	for (uint32_t i = 0; i < props->count_props; i++) {
		drmModePropertyPtr p = drmModeGetProperty(fd, props->props[i]);
		if (p) {
			if (strcmp(p->name, name) == 0)
				id = p->prop_id;
			drmModeFreeProperty(p);
		}
		if (id)
			break;
	}
	drmModeFreeObjectProperties(props);
	return id;
}

struct dumb_fb {
	uint32_t fb_id;
	uint32_t handle;
	uint32_t pitch;
	uint64_t size;
	uint32_t *map;
};

static int create_dumb_fb(int fd, uint32_t w, uint32_t h, int depth, struct dumb_fb *out)
{
	struct drm_mode_create_dumb creq = { .width = w, .height = h, .bpp = 32 };
	if (drmIoctl(fd, DRM_IOCTL_MODE_CREATE_DUMB, &creq) < 0)
		return -1;
	out->handle = creq.handle;
	out->pitch = creq.pitch;
	out->size = creq.size;
	if (drmModeAddFB(fd, w, h, depth, 32, out->pitch, out->handle, &out->fb_id) < 0)
		return -1;
	struct drm_mode_map_dumb mreq = { .handle = out->handle };
	if (drmIoctl(fd, DRM_IOCTL_MODE_MAP_DUMB, &mreq) < 0)
		return -1;
	out->map = mmap(NULL, out->size, PROT_READ | PROT_WRITE, MAP_SHARED, fd, mreq.offset);
	if (out->map == MAP_FAILED)
		return -1;
	for (size_t i = 0; i < out->size / 4; i++)
		out->map[i] = (depth == 32) ? 0xFFFFFFFFU : 0x001A1B26U;
	return 0;
}

static void on_page_flip(int fd, unsigned int frame, unsigned int sec,
			 unsigned int usec, void *data)
{
	(void)fd; (void)frame; (void)sec; (void)usec;
	int *pending = (int *)data;
	*pending = 0;
}

static void run_fullframe_flip_bench(int fd, uint32_t crtc_id, struct dumb_fb *fbs,
				     int frames, const char *label)
{
	unsigned long f0 = read_sysfs_ul("frames_blitted");
	unsigned long b0 = read_sysfs_ul("bytes_blitted");
	unsigned long n0 = read_sysfs_ul("neon_blits");
	uint64_t t0 = now_ns();

	drmEventContext ev = { .version = 2, .page_flip_handler = on_page_flip };
	for (int i = 0; i < frames; i++) {
		int pending = 1;
		if (drmModePageFlip(fd, crtc_id, fbs[i & 1].fb_id,
				    DRM_MODE_PAGE_FLIP_EVENT, &pending) == 0) {
			while (pending)
				drmHandleEvent(fd, &ev);
		}
	}

	uint64_t dt_ns = now_ns() - t0;
	unsigned long df = read_sysfs_ul("frames_blitted") - f0;
	unsigned long db = read_sysfs_ul("bytes_blitted") - b0;
	unsigned long dn = read_sysfs_ul("neon_blits") - n0;
	double sec = (double)dt_ns / 1e9;
	printf("[FULL 1080p %-20s] %3lu frames in %.3fs -> %6.2f FPS | %6.1f MiB/s WC | neon_frames=%lu\n",
	       label, df, sec, (double)df / sec, ((double)db / (1024.0 * 1024.0)) / sec, dn);
}

static void run_sparse_bench(int fd, uint32_t plane_id, uint32_t prop_fb_id,
			     uint32_t prop_damage_id, struct dumb_fb *fbs,
			     int frames, const char *label)
{
	unsigned long f0 = read_sysfs_ul("frames_blitted");
	unsigned long b0 = read_sysfs_ul("bytes_blitted");
	unsigned long c0 = read_sysfs_ul("clips_blitted");
	drmEventContext ev = { .version = 2, .page_flip_handler = on_page_flip };
	uint64_t t0 = now_ns();

	int prev_cx = 300, prev_cy = 200;
	for (int i = 0; i < frames; i++) {
		struct dumb_fb *fb = &fbs[i & 1];
		int cx = 300 + (i * 4) % 1200;
		int cy = 200 + (i * 2) % 650;

		struct drm_mode_rect clips[5] = {
			{ .x1 = 24, .y1 = 6, .x2 = 164, .y2 = 32 },
			{ .x1 = prev_cx, .y1 = prev_cy, .x2 = prev_cx + 28, .y2 = prev_cy + 28 },
			{ .x1 = cx, .y1 = cy, .x2 = cx + 28, .y2 = cy + 28 },
			{ .x1 = 80, .y1 = 420, .x2 = 760, .y2 = 444 },
			{ .x1 = 932, .y1 = 1018, .x2 = 988, .y2 = 1074 },
		};
		prev_cx = cx;
		prev_cy = cy;
		fb->map[cy * (fb->pitch / 4) + cx] = 0x007AA2F7U;

		uint32_t blob_id = 0;
		drmModeCreatePropertyBlob(fd, clips, sizeof(clips), &blob_id);

		int pending = 1;
		drmModeAtomicReqPtr req = drmModeAtomicAlloc();
		drmModeAtomicAddProperty(req, plane_id, prop_fb_id, fb->fb_id);
		drmModeAtomicAddProperty(req, plane_id, prop_damage_id, blob_id);
		if (drmModeAtomicCommit(fd, req, DRM_MODE_PAGE_FLIP_EVENT, &pending) == 0) {
			while (pending)
				drmHandleEvent(fd, &ev);
		}
		drmModeAtomicFree(req);
		drmModeDestroyPropertyBlob(fd, blob_id);
	}

	uint64_t dt_ns = now_ns() - t0;
	unsigned long df = read_sysfs_ul("frames_blitted") - f0;
	unsigned long db = read_sysfs_ul("bytes_blitted") - b0;
	unsigned long dc = read_sysfs_ul("clips_blitted") - c0;
	double sec = (double)dt_ns / 1e9;
	double kib_per_frame = df ? ((double)db / 1024.0 / (double)df) : 0.0;
	double saving_pct = 100.0 * (1.0 - (kib_per_frame / 8100.0));

	printf("[%s] %3lu frames in %.3fs -> %6.2f FPS | %6.1f KiB/frame (%5.2f%% saved) | %.1f clips/frame\n",
	       label, df, sec, (double)df / sec, kib_per_frame, saving_pct,
	       df ? ((double)dc / (double)df) : 0.0);
}

static void run_hw_cursor_bench(int fd, uint32_t crtc_id, struct dumb_fb *cur_fb, int frames)
{
	drmModeSetCursor(fd, crtc_id, cur_fb->handle, 64, 64);
	unsigned long f0 = read_sysfs_ul("frames_blitted");
	unsigned long b0 = read_sysfs_ul("bytes_blitted");
	unsigned long cc0 = read_sysfs_ul("cursor_commits");
	uint64_t t0 = now_ns();

	for (int i = 0; i < frames; i++) {
		int cx = 100 + (i * 5) % 1700;
		int cy = 100 + (i * 3) % 880;
		drmModeMoveCursor(fd, crtc_id, cx, cy);
	}

	uint64_t dt_ns = now_ns() - t0;
	unsigned long df = read_sysfs_ul("frames_blitted") - f0;
	unsigned long db = read_sysfs_ul("bytes_blitted") - b0;
	unsigned long dcc = read_sysfs_ul("cursor_commits") - cc0;
	double sec = (double)dt_ns / 1e9;
	double us_per_move = ((double)dt_ns / 1e3) / (double)frames;
	double kib_per_frame = df ? ((double)db / 1024.0 / (double)df) : 0.0;

	printf("[HW CURSOR PLANE (0-GL FastPath)] %3lu moves in %.3fs -> %6.1f FPS (%5.1f us/move) | %5.1f KiB/move | cursor_commits=%lu\n",
	       df, sec, (double)df / sec, us_per_move, kib_per_frame, dcc);
	drmModeSetCursor(fd, crtc_id, 0, 0, 0);
}

static void bench_read_bandwidth(const char *path, size_t offset, size_t frame_bytes, int iters)
{
	int fd = open(path, O_RDONLY);
	if (fd < 0) {
		printf("[CAPTURE %s] open failed: %s\n", path, strerror(errno));
		return;
	}
	uint8_t *map = mmap(NULL, offset + frame_bytes, PROT_READ, MAP_SHARED, fd, 0);
	if (map == MAP_FAILED) {
		printf("[CAPTURE %s] mmap failed: %s\n", path, strerror(errno));
		close(fd);
		return;
	}
	uint8_t *dst = malloc(frame_bytes);
	volatile uint64_t sink = 0;
	uint64_t t0 = now_ns();
	for (int i = 0; i < iters; i++) {
		memcpy(dst, map + offset, frame_bytes);
		sink ^= ((uint64_t *)dst)[i * 17];
	}
	uint64_t dt_ns = now_ns() - t0;
	(void)sink;
	double ms_per_frame = ((double)dt_ns / 1e6) / (double)iters;
	double mbps = ((double)frame_bytes * (double)iters / (1024.0 * 1024.0)) / ((double)dt_ns / 1e9);
	printf("[CAPTURE %-16s] %2d frames read: %6.2f ms/frame | %7.1f MiB/s (max %5.1f FPS ceiling)\n",
	       path, iters, ms_per_frame, mbps, 1000.0 / ms_per_frame);
	free(dst);
	munmap(map, offset + frame_bytes);
	close(fd);
}

int main(void)
{
	int fd = open("/dev/dri/card0", O_RDWR | O_CLOEXEC);
	if (fd < 0) {
		perror("open /dev/dri/card0");
		return 1;
	}
	drmSetClientCap(fd, DRM_CLIENT_CAP_UNIVERSAL_PLANES, 1);
	drmSetClientCap(fd, DRM_CLIENT_CAP_ATOMIC, 1);

	drmModeResPtr res = drmModeGetResources(fd);
	drmModePlaneResPtr pres = drmModeGetPlaneResources(fd);
	printf("[KMS TOPOLOGY] crtcs=%d connectors=%d planes=%u (Primary + Dedicated Cursor Plane)\n",
	       res->count_crtcs, res->count_connectors, pres->count_planes);

	uint32_t crtc_id = res->crtcs[0];
	uint32_t conn_id = res->connectors[0];
	uint32_t primary_id = pres->planes[0];
	drmModeConnectorPtr conn = drmModeGetConnector(fd, conn_id);
	drmModeModeInfo mode = conn->modes[0];

	struct dumb_fb fbs[2], cur_fb;
	if (create_dumb_fb(fd, mode.hdisplay, mode.vdisplay, 24, &fbs[0]) < 0 ||
	    create_dumb_fb(fd, mode.hdisplay, mode.vdisplay, 24, &fbs[1]) < 0 ||
	    create_dumb_fb(fd, 64, 64, 32, &cur_fb) < 0) {
		perror("create_dumb_fb");
		return 1;
	}

	drmModeSetCrtc(fd, crtc_id, fbs[0].fb_id, 0, 0, &conn_id, 1, &mode);
	uint32_t prop_fb_id = find_prop_id(fd, primary_id, DRM_MODE_OBJECT_PLANE, "FB_ID");
	uint32_t prop_damage_id = find_prop_id(fd, primary_id, DRM_MODE_OBJECT_PLANE, "FB_DAMAGE_CLIPS");

	write_sysfs_str("pace_vblank", "N");
	write_sysfs_str("multi_clip", "Y");
	write_sysfs_str("auto_diff", "N");

	/* 1. Uncapped 1080p full-frame async flip: Scalar vs 128-bit Kernel NEON STNP (1-hop) */
	write_sysfs_str("use_neon", "N");
	run_fullframe_flip_bench(fd, crtc_id, fbs, 200, "Scalar 64b LDP/STP");

	write_sysfs_str("use_neon", "Y");
	run_fullframe_flip_bench(fd, crtc_id, fbs, 200, "NEON 128b SIMD STNP");

	/* 1b. Uncapped 1080p flip WITH auto_diff=Y (compositor omits FB_DAMAGE_CLIPS, 1% UI dirty) */
	write_sysfs_str("auto_diff", "Y");
	{
		unsigned long f0 = read_sysfs_ul("frames_blitted");
		unsigned long b0 = read_sysfs_ul("bytes_blitted");
		drmEventContext ev = { .version = 2, .page_flip_handler = on_page_flip };
		uint64_t t0 = now_ns();
		for (int i = 0; i < 200; i++) {
			struct dumb_fb *fb = &fbs[i & 1];
			/* Mutate ~1% of frame (20 lines x 480 px = 37.5 KiB) without passing FB_DAMAGE_CLIPS */
			uint32_t color = 0x00203040U + (uint32_t)i;
			for (int y = 400; y < 420; y++)
				for (int x = 100; x < 580; x++)
					fb->map[y * (fb->pitch / 4) + x] = color;
			int pending = 1;
			if (drmModePageFlip(fd, crtc_id, fb->fb_id, DRM_MODE_PAGE_FLIP_EVENT, &pending) == 0)
				while (pending) drmHandleEvent(fd, &ev);
		}
		uint64_t dt_ns = now_ns() - t0;
		unsigned long df = read_sysfs_ul("frames_blitted") - f0;
		unsigned long db = read_sysfs_ul("bytes_blitted") - b0;
		double sec = (double)dt_ns / 1e9;
		double kib = df ? ((double)db / 1024.0 / (double)df) : 0.0;
		printf("[AUTO-DIFF 1080p (no damage clips)] %3lu frames in %.3fs -> %6.2f FPS | %6.1f KiB/frame (%5.2f%% MMZ write saved)\n",
		       df, sec, (double)df / sec, kib, 100.0 * (1.0 - kib / 8100.0));
	}

	/* 2. A/B Sparse Multi-Region Desktop Damage (uncapped async pageflip!) */
	write_sysfs_str("auto_diff", "N");
	write_sysfs_str("multi_clip", "N");
	run_sparse_bench(fd, primary_id, prop_fb_id, prop_damage_id, fbs, 300,
			 "SPARSE v1.0 multi_clip=N (merged)");

	write_sysfs_str("multi_clip", "Y");
	run_sparse_bench(fd, primary_id, prop_fb_id, prop_damage_id, fbs, 300,
			 "SPARSE v2.0 multi_clip=Y (16-clip)");
	write_sysfs_str("auto_diff", "Y");

	/* 3. Dedicated Hardware Cursor Plane Fast-Path (0 OpenGL passes) */
	run_hw_cursor_bench(fd, crtc_id, &cur_fb, 300);

	/* 4. Capture Read Bandwidth: /dev/fb0 vs /dev/hi3403_tap */
	int tap_hold = open("/dev/hi3403_tap", O_RDONLY);
	drmModeSetCrtc(fd, crtc_id, fbs[0].fb_id, 0, 0, &conn_id, 1, &mode);
	size_t frame_bytes = (size_t)mode.hdisplay * (size_t)mode.vdisplay * 4;
	bench_read_bandwidth("/dev/fb0", 0, frame_bytes, 10);
	bench_read_bandwidth("/dev/hi3403_tap", 4096, frame_bytes, 40);

	write_sysfs_str("use_neon", "N");
	write_sysfs_str("pace_vblank", "Y");
	if (tap_hold >= 0)
		close(tap_hold);
	close(fd);
	return 0;
}
