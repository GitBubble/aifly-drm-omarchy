KVER ?= $(shell uname -r)
KDIR ?= /lib/modules/$(KVER)/build
PWD  := $(shell pwd)

.PHONY: all fetch modules tools check load unload omarchy-rootfs start-omarchy package clean

all: modules tools

fetch:
	./scripts/fetch_drm_core.sh

modules: fetch
	$(MAKE) -C $(KDIR) M=$(PWD) modules

tools: tools/verify_caps tools/grab_gfbg_stream

tools/verify_caps: tools/verify_caps.c
	$(CC) -O2 -Wall $< -I/usr/include/libdrm -ldrm -o $@

tools/grab_gfbg_stream: tools/grab_gfbg_stream.c
	$(CC) -O3 -Wall $< -o $@

load:
	./scripts/load_drm.sh

unload:
	./scripts/unload_drm.sh

check: tools load
	./tools/verify_caps

omarchy-rootfs:
	./scripts/bootstrap_omarchy_rootfs.sh

start-omarchy:
	./scripts/start_omarchy_desktop.sh

package: tools
	mkdir -p dist
	tar -czf dist/aifly-drm-$(KVER)-arm64-prebuilt.tar.gz \
		*.ko scripts/ tools/verify_caps tools/grab_gfbg_stream README.md LICENSE

clean:
	$(MAKE) -C $(KDIR) M=$(PWD) clean
	rm -f tools/verify_caps tools/grab_gfbg_stream
