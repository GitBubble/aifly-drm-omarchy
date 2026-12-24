#!/usr/bin/env bash
# SPDX-License-Identifier: MIT
set -euo pipefail
ROOT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"

# Keep aifly-desktop-vo.service running (maintains VO DHD0 + HDMI 1080P60 + /dev/fb0 show=ON)
if systemctl is-active --quiet lightdm.service 2>/dev/null; then
    systemctl stop lightdm.service 2>/dev/null || true
fi

for mod in drm_panel_orientation_quirks drm drm_kms_helper drm_shmem_helper hi3403_drm; do
    if ! [[ -d "/sys/module/$mod" ]]; then
        if [[ -f "$ROOT_DIR/${mod}.ko" ]]; then
            insmod "$ROOT_DIR/${mod}.ko"
        elif [[ -f "/opt/hi3403_drm/${mod}.ko" ]]; then
            insmod "/opt/hi3403_drm/${mod}.ko"
        else
            echo "ERROR: ${mod}.ko not found. Run 'make modules' first." >&2
            exit 1
        fi
    fi
done

for _ in $(seq 1 30); do
    [[ -e /dev/dri/card0 ]] && break
    sleep 0.01
done
chgrp video /dev/dri/card0
chmod 660 /dev/dri/card0
[[ -e /dev/hi3403_tap ]] && chmod 444 /dev/hi3403_tap || true
