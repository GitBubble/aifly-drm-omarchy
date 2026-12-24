#!/usr/bin/env bash
# SPDX-License-Identifier: MIT
set -euo pipefail
ROOT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"

# Keep aifly-desktop-vo.service running (maintains VO DHD0 + HDMI 1080P60 + /dev/fb0 show=ON)
systemctl stop lightdm.service 2>/dev/null || true

for mod in drm_panel_orientation_quirks drm drm_kms_helper drm_shmem_helper hi3403_drm; do
    if ! lsmod | awk '{print $1}' | grep -qx "$mod"; then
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

udevadm settle --timeout=3 2>/dev/null || true
chgrp video /dev/dri/card0
chmod 660 /dev/dri/card0
[[ -e /dev/hi3403_tap ]] && chmod 444 /dev/hi3403_tap || true
ls -la /dev/dri/card0
