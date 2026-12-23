#!/usr/bin/env bash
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

# Fix out-of-tree TRACE_INCLUDE_PATH resolution in drm_trace.h
sed -i 's|^#define TRACE_INCLUDE_PATH .*|#define TRACE_INCLUDE_PATH .|' \
    "$DST/drivers/gpu/drm/drm_trace.h"

echo "[fetch_drm_core] Ready."
