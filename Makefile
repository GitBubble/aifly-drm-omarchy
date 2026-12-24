# SPDX-License-Identifier: MIT
KVER ?= $(shell uname -r)
KDIR ?= /lib/modules/$(KVER)/build
PWD  := $(shell pwd)

TOOLS := tools/verify_caps tools/bench_drm_multiclip tools/hi3403_tap_rec tools/uinput_ctl

.PHONY: all fetch modules tools check check-readme check-license bench load unload omarchy-rootfs start-omarchy clean

all: modules tools

fetch:
	./scripts/fetch_drm_core.sh

modules: fetch
	$(MAKE) -C $(KDIR) M=$(PWD) modules

tools: $(TOOLS)

tools/verify_caps: tools/verify_caps.c
	$(CC) -O2 -Wall $< -I/usr/include/libdrm -ldrm -o $@

tools/bench_drm_multiclip: tools/bench_drm_multiclip.c
	$(CC) -O3 -Wall $< -I/usr/include/libdrm -ldrm -o $@

tools/hi3403_tap_rec: tools/hi3403_tap_rec.c
	$(CC) -O3 -Wall $< -o $@

tools/uinput_ctl: tools/uinput_ctl.c
	$(CC) -O3 -Wall $< -lm -o $@

load:
	./scripts/load_drm.sh

unload:
	./scripts/unload_drm.sh

check: tools load
	./tools/verify_caps

bench: tools load
	./tools/bench_drm_multiclip

check-readme:
	python3 ./scripts/check_readme.py README.md

check-license:
	python3 ./scripts/check_license.py

omarchy-rootfs:
	./scripts/bootstrap_omarchy_rootfs.sh

start-omarchy:
	./scripts/start_omarchy_desktop.sh

clean:
	$(MAKE) -C $(KDIR) M=$(PWD) clean
	rm -f $(TOOLS) tools/grab_gfbg_stream
