#!/usr/bin/env bash
# SPDX-License-Identifier: MIT
set -euo pipefail

ROOT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
KVER_BASE="6.6.86"
DST="$ROOT_DIR/linux-$KVER_BASE"

if [[ -f "$DST/drivers/gpu/drm/drm_drv.c" && -f "$DST/drivers/video/hdmi.c" ]]; then
    echo "[fetch_drm_core] Linux $KVER_BASE DRM sources already present at $DST"
    exit 0
fi

echo "[fetch_drm_core] Streaming Linux v$KVER_BASE DRM & DMA-BUF sources..."
mkdir -p "$DST/drivers/video"
curl -fSL "https://cdn.kernel.org/pub/linux/kernel/v6.x/linux-${KVER_BASE}.tar.xz" | \
  tar -xJ -C "$DST" --strip-components=1 \
    "linux-${KVER_BASE}/drivers/gpu/drm" \
    "linux-${KVER_BASE}/drivers/dma-buf/sync_file.c" \
    "linux-${KVER_BASE}/drivers/video/hdmi.c" \
    "linux-${KVER_BASE}/include/drm" \
    "linux-${KVER_BASE}/include/linux/sync_file.h"

# Fix out-of-tree TRACE_INCLUDE_PATH resolution in drm_trace.h (GPL-2.0 Section 2(a) patch)
PATCH_FILE="$ROOT_DIR/kernel/patches/0001-drm-trace-out-of-tree-include-path.patch"
if [[ ! -f "$PATCH_FILE" ]]; then
    echo "[fetch_drm_core] ERROR: missing patch file $PATCH_FILE" >&2
    exit 1
fi
if command -v patch >/dev/null 2>&1; then
    patch -d "$DST" -p1 -N --batch < "$PATCH_FILE"
else
    sed -i 's|^#define TRACE_INCLUDE_PATH .*|#define TRACE_INCLUDE_PATH .|' \
        "$DST/drivers/gpu/drm/drm_trace.h"
fi

echo "[fetch_drm_core] Ready."
