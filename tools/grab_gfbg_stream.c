// SPDX-License-Identifier: GPL-2.0
/*
 * grab_gfbg_stream.c - Low-overhead tear-free hardware scanout recorder for Hi3403 GFBG
 *
 * Reads FBIOGET_VSCREENINFO on each tick to follow hi3403_drm's live hardware
 * double-buffered front scanout offset (yoffset = 0 or 1080) and streams raw
 * 1920x1080 BGR0 frames to stdout for ffmpeg encoding.
 */
#define _GNU_SOURCE
#include <errno.h>
#include <fcntl.h>
#include <linux/fb.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <sys/ioctl.h>
#include <sys/mman.h>
#include <time.h>
#include <unistd.h>

int main(int argc, char **argv)
{
	const char *fb_dev = (argc > 1) ? argv[1] : "/dev/fb0";
	int fps = (argc > 2) ? atoi(argv[2]) : 30;
	int total_frames = (argc > 3) ? atoi(argv[3]) : 360; /* default 12s @ 30fps */

	if (fps <= 0 || fps > 60)
		fps = 30;
	if (total_frames <= 0)
		total_frames = 300;

	int fd = open(fb_dev, O_RDONLY);
	if (fd < 0) {
		perror("open fb");
		return 1;
	}

	struct fb_fix_screeninfo fix;
	struct fb_var_screeninfo var;
	if (ioctl(fd, FBIOGET_FSCREENINFO, &fix) < 0 ||
	    ioctl(fd, FBIOGET_VSCREENINFO, &var) < 0) {
		perror("FBIOGET_*SCREENINFO");
		close(fd);
		return 1;
	}

	size_t stride = fix.line_length;
	size_t frame_bytes = stride * var.yres;
	size_t map_len = (fix.smem_len >= frame_bytes * 2) ? (frame_bytes * 2) : frame_bytes;

	uint8_t *map = mmap(NULL, map_len, PROT_READ, MAP_SHARED, fd, 0);
	if (map == MAP_FAILED) {
		perror("mmap fb");
		close(fd);
		return 1;
	}

	const long period_ns = 1000000000L / fps;
	struct timespec next_ts;
	clock_gettime(CLOCK_MONOTONIC, &next_ts);

	for (int i = 0; i < total_frames; i++) {
		if (ioctl(fd, FBIOGET_VSCREENINFO, &var) < 0)
			var.yoffset = 0;

		size_t byte_off = (size_t)var.yoffset * stride;
		if (byte_off + frame_bytes > map_len)
			byte_off = 0;

		const uint8_t *ptr = map + byte_off;
		size_t rem = frame_bytes;
		while (rem > 0) {
			ssize_t nw = write(STDOUT_FILENO, ptr, rem);
			if (nw < 0) {
				if (errno == EINTR)
					continue;
				goto out;
			}
			ptr += nw;
			rem -= (size_t)nw;
		}

		next_ts.tv_nsec += period_ns;
		while (next_ts.tv_nsec >= 1000000000L) {
			next_ts.tv_sec += 1;
			next_ts.tv_nsec -= 1000000000L;
		}
		clock_nanosleep(CLOCK_MONOTONIC, TIMER_ABSTIME, &next_ts, NULL);
	}

out:
	munmap(map, map_len);
	close(fd);
	return 0;
}
