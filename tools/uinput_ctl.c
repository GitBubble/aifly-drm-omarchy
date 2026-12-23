// SPDX-License-Identifier: MIT
/*
 * uinput_ctl.c - Hardware-level 120Hz Cubic-Bezier Virtual Mouse & Keyboard
 *                via Linux /dev/uinput for Wayland / seatd / Hyprland
 *
 * Creates a real kernel libinput mouse + keyboard device recognized natively by
 * seatd & Hyprland, rendering a smooth visible desktop cursor with sub-pixel
 * error accumulation, natural cubic ease-in-out trajectories, hover pauses,
 * clicks, drags, and keyboard shortcuts.
 *
 * Script DSL (one command per line, '#' comments allowed):
 *   origin                         # Clamp cursor to (0,0) and reset internal (cx,cy)=(0,0)
 *   moveto <x> <y> <duration_ms>   # Smooth 120Hz cubic-bezier glide to (x,y)
 *   click [left|right|middle]      # Mouse button click with 45ms human press
 *   down [left|right]              # Hold mouse button (for window/split drag)
 *   up [left|right]                # Release mouse button
 *   scroll <dy>                    # Mouse wheel scroll
 *   sleep <ms>                     # Pause (allows UI hover animations/popups)
 *   key <ENTER|ESC|SUPER|TAB|SPACE>
 *   type <ascii_text>              # Type literal ASCII line via uinput keycodes
 *   sh <shell_command>             # Run synchronized shell action at exact beat
 */
#define _GNU_SOURCE
#include <ctype.h>
#include <errno.h>
#include <fcntl.h>
#include <linux/input.h>
#include <linux/uinput.h>
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <time.h>
#include <unistd.h>

static int g_fd = -1;
static double g_cx = 0.0;
static double g_cy = 0.0;

static void msleep(int ms)
{
	if (ms <= 0)
		return;
	struct timespec ts = { .tv_sec = ms / 1000, .tv_nsec = (ms % 1000) * 1000000L };
	nanosleep(&ts, NULL);
}

static void emit(int fd, uint16_t type, uint16_t code, int32_t val)
{
	struct input_event ie;
	memset(&ie, 0, sizeof(ie));
	ie.type = type;
	ie.code = code;
	ie.value = val;
	ssize_t unused = write(fd, &ie, sizeof(ie));
	(void)unused;
}

static void syn(int fd)
{
	emit(fd, EV_SYN, SYN_REPORT, 0);
}

static void move_rel_exact(int dx, int dy)
{
	if (dx != 0)
		emit(g_fd, EV_REL, REL_X, dx);
	if (dy != 0)
		emit(g_fd, EV_REL, REL_Y, dy);
	if (dx != 0 || dy != 0)
		syn(g_fd);
}

static void cmd_origin(void)
{
	/* Step at 125Hz (well within evdev 64-event queue) to top-left (0,0) */
	for (int i = 0; i < 36; i++) {
		move_rel_exact(-60, -35);
		msleep(8);
	}
	g_cx = 0.0;
	g_cy = 0.0;
	msleep(40);
}

static double ease_in_out_cubic(double t)
{
	return t < 0.5 ? 4.0 * t * t * t : 1.0 - pow(-2.0 * t + 2.0, 3.0) / 2.0;
}

/*
 * Natural human mouse arc using quadratic Bezier curve with slight perpendicular
 * curvature + 120Hz sub-pixel residual accumulator (requires flat accel_profile
 * in Hyprland input.lua so 1 uinput count == 1.00 screen pixel!).
 */
static void cmd_moveto(double tx, double ty, int duration_ms)
{
	if (duration_ms < 16)
		duration_ms = 16;

	const double sx = g_cx;
	const double sy = g_cy;
	const double dx = tx - sx;
	const double dy = ty - sy;
	const double dist = hypot(dx, dy);

	/* Gentle human arc control point (6% perpendicular offset, capped at 42px) */
	double arc = fmin(42.0, dist * 0.06);
	double nx = (dist > 1.0) ? (-dy / dist) : 0.0;
	double ny = (dist > 1.0) ? (dx / dist) : 0.0;
	double ctrl_x = 0.5 * (sx + tx) + nx * arc;
	double ctrl_y = 0.5 * (sy + ty) + ny * arc;

	int steps = (duration_ms * 90) / 1000;
	if (steps < 2)
		steps = 2;

	struct timespec next_ts;
	clock_gettime(CLOCK_MONOTONIC, &next_ts);
	const long step_ns = ((long)duration_ms * 1000000L) / steps;

	double cur_ix = sx;
	double cur_iy = sy;

	for (int i = 1; i <= steps; i++) {
		double u = ease_in_out_cubic((double)i / (double)steps);
		double omt = 1.0 - u;
		double px = omt * omt * sx + 2.0 * omt * u * ctrl_x + u * u * tx;
		double py = omt * omt * sy + 2.0 * omt * u * ctrl_y + u * u * ty;

		int step_dx = (int)llround(px - cur_ix);
		int step_dy = (int)llround(py - cur_iy);
		if (step_dx != 0 || step_dy != 0) {
			move_rel_exact(step_dx, step_dy);
			cur_ix += (double)step_dx;
			cur_iy += (double)step_dy;
		}

		next_ts.tv_nsec += step_ns;
		while (next_ts.tv_nsec >= 1000000000L) {
			next_ts.tv_sec += 1;
			next_ts.tv_nsec -= 1000000000L;
		}
		clock_nanosleep(CLOCK_MONOTONIC, TIMER_ABSTIME, &next_ts, NULL);
	}

	g_cx = cur_ix;
	g_cy = cur_iy;
}

static uint16_t parse_btn(const char *s)
{
	if (s && strcmp(s, "right") == 0)
		return BTN_RIGHT;
	if (s && strcmp(s, "middle") == 0)
		return BTN_MIDDLE;
	return BTN_LEFT;
}

static int char_to_key(char c, uint16_t *code, int *shift)
{
	*shift = 0;
	if (c >= 'a' && c <= 'z') {
		static const uint16_t map[26] = {
			KEY_A, KEY_B, KEY_C, KEY_D, KEY_E, KEY_F, KEY_G, KEY_H, KEY_I,
			KEY_J, KEY_K, KEY_L, KEY_M, KEY_N, KEY_O, KEY_P, KEY_Q, KEY_R,
			KEY_S, KEY_T, KEY_U, KEY_V, KEY_W, KEY_X, KEY_Y, KEY_Z
		};
		*code = map[c - 'a'];
		return 0;
	}
	if (c >= 'A' && c <= 'Z') {
		*shift = 1;
		int dummy = 0;
		int r = char_to_key((char)tolower((unsigned char)c), code, &dummy);
		*shift = 1;
		return r;
	}
	if (c >= '1' && c <= '9') {
		*code = KEY_1 + (uint16_t)(c - '1');
		return 0;
	}
	if (c == '0') { *code = KEY_0; return 0; }
	switch (c) {
	case ' ': *code = KEY_SPACE; return 0;
	case '-': *code = KEY_MINUS; return 0;
	case '_': *code = KEY_MINUS; *shift = 1; return 0;
	case '=': *code = KEY_EQUAL; return 0;
	case '+': *code = KEY_EQUAL; *shift = 1; return 0;
	case '/': *code = KEY_SLASH; return 0;
	case '?': *code = KEY_SLASH; *shift = 1; return 0;
	case '.': *code = KEY_DOT; return 0;
	case ',': *code = KEY_COMMA; return 0;
	case ':': *code = KEY_SEMICOLON; *shift = 1; return 0;
	case ';': *code = KEY_SEMICOLON; return 0;
	case '\'': *code = KEY_APOSTROPHE; return 0;
	case '"': *code = KEY_APOSTROPHE; *shift = 1; return 0;
	case '[': *code = KEY_LEFTBRACE; return 0;
	case ']': *code = KEY_RIGHTBRACE; return 0;
	case '(': *code = KEY_9; *shift = 1; return 0;
	case ')': *code = KEY_0; *shift = 1; return 0;
	case '!': *code = KEY_1; *shift = 1; return 0;
	case '@': *code = KEY_2; *shift = 1; return 0;
	case '#': *code = KEY_3; *shift = 1; return 0;
	case '$': *code = KEY_4; *shift = 1; return 0;
	case '%': *code = KEY_5; *shift = 1; return 0;
	case '*': *code = KEY_8; *shift = 1; return 0;
	default: return -1;
	}
}

static void tap_key(uint16_t code, int shift)
{
	if (shift) {
		emit(g_fd, EV_KEY, KEY_LEFTSHIFT, 1);
		syn(g_fd);
		msleep(6);
	}
	emit(g_fd, EV_KEY, code, 1);
	syn(g_fd);
	msleep(16);
	emit(g_fd, EV_KEY, code, 0);
	syn(g_fd);
	if (shift) {
		msleep(6);
		emit(g_fd, EV_KEY, KEY_LEFTSHIFT, 0);
		syn(g_fd);
	}
	msleep(18);
}

static int setup_uinput(void)
{
	int fd = open("/dev/uinput", O_WRONLY | O_NONBLOCK);
	if (fd < 0) {
		perror("open /dev/uinput");
		return -1;
	}

	ioctl(fd, UI_SET_EVBIT, EV_KEY);
	ioctl(fd, UI_SET_EVBIT, EV_REL);
	ioctl(fd, UI_SET_EVBIT, EV_SYN);

	ioctl(fd, UI_SET_RELBIT, REL_X);
	ioctl(fd, UI_SET_RELBIT, REL_Y);
	ioctl(fd, UI_SET_RELBIT, REL_WHEEL);

	ioctl(fd, UI_SET_KEYBIT, BTN_LEFT);
	ioctl(fd, UI_SET_KEYBIT, BTN_RIGHT);
	ioctl(fd, UI_SET_KEYBIT, BTN_MIDDLE);

	for (int k = KEY_ESC; k <= KEY_MICMUTE; k++)
		ioctl(fd, UI_SET_KEYBIT, k);

	struct uinput_setup usetup;
	memset(&usetup, 0, sizeof(usetup));
	usetup.id.bustype = BUS_USB;
	usetup.id.vendor = 0x1209;
	usetup.id.product = 0x3403;
	snprintf(usetup.name, UINPUT_MAX_NAME_SIZE, "Hi3403 Omarchy Virtual HID");

	if (ioctl(fd, UI_DEV_SETUP, &usetup) < 0 || ioctl(fd, UI_DEV_CREATE) < 0) {
		perror("UI_DEV_SETUP/CREATE");
		close(fd);
		return -1;
	}
	return fd;
}

int main(int argc, char **argv)
{
	FILE *in = stdin;
	if (argc > 1 && strcmp(argv[1], "-") != 0) {
		in = fopen(argv[1], "r");
		if (!in) {
			perror("fopen script");
			return 1;
		}
	}

	g_fd = setup_uinput();
	if (g_fd < 0)
		return 1;

	/* Give seatd / libinput / Hyprland 700ms to hotplug-attach the new evdev node */
	msleep(700);

	char line[1024];
	while (fgets(line, sizeof(line), in)) {
		char *p = line;
		while (*p && isspace((unsigned char)*p))
			p++;
		if (!*p || *p == '#')
			continue;
		size_t len = strlen(p);
		while (len > 0 && (p[len - 1] == '\n' || p[len - 1] == '\r'))
			p[--len] = '\0';

		if (strcmp(p, "origin") == 0) {
			cmd_origin();
		} else if (strncmp(p, "moveto ", 7) == 0) {
			double x = 0, y = 0;
			int ms = 400;
			if (sscanf(p + 7, "%lf %lf %d", &x, &y, &ms) >= 2)
				cmd_moveto(x, y, ms);
		} else if (strncmp(p, "click", 5) == 0) {
			char bname[32] = "left";
			sscanf(p + 5, "%31s", bname);
			uint16_t btn = parse_btn(bname);
			emit(g_fd, EV_KEY, btn, 1);
			syn(g_fd);
			msleep(45);
			emit(g_fd, EV_KEY, btn, 0);
			syn(g_fd);
			msleep(35);
		} else if (strncmp(p, "down", 4) == 0) {
			char bname[32] = "left";
			sscanf(p + 4, "%31s", bname);
			emit(g_fd, EV_KEY, parse_btn(bname), 1);
			syn(g_fd);
			msleep(30);
		} else if (strncmp(p, "up", 2) == 0) {
			char bname[32] = "left";
			sscanf(p + 2, "%31s", bname);
			emit(g_fd, EV_KEY, parse_btn(bname), 0);
			syn(g_fd);
			msleep(30);
		} else if (strncmp(p, "scroll ", 7) == 0) {
			int dy = atoi(p + 7);
			emit(g_fd, EV_REL, REL_WHEEL, dy);
			syn(g_fd);
			msleep(40);
		} else if (strncmp(p, "sleep ", 6) == 0) {
			msleep(atoi(p + 6));
		} else if (strncmp(p, "key ", 4) == 0) {
			char kname[32];
			if (sscanf(p + 4, "%31s", kname) == 1) {
				if (strcmp(kname, "ENTER") == 0) tap_key(KEY_ENTER, 0);
				else if (strcmp(kname, "ESC") == 0) tap_key(KEY_ESC, 0);
				else if (strcmp(kname, "TAB") == 0) tap_key(KEY_TAB, 0);
				else if (strcmp(kname, "SPACE") == 0) tap_key(KEY_SPACE, 0);
				else if (strcmp(kname, "SUPER") == 0) tap_key(KEY_LEFTMETA, 0);
			}
		} else if (strncmp(p, "type ", 5) == 0) {
			const char *txt = p + 5;
			for (size_t i = 0; txt[i]; i++) {
				uint16_t code;
				int shift = 0;
				if (char_to_key(txt[i], &code, &shift) == 0)
					tap_key(code, shift);
			}
		} else if (strncmp(p, "sh ", 3) == 0) {
			int rc = system(p + 3);
			(void)rc;
		}
	}

	msleep(150);
	ioctl(g_fd, UI_DEV_DESTROY);
	close(g_fd);
	if (in != stdin)
		fclose(in);
	return 0;
}
