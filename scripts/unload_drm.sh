#!/usr/bin/env bash
set -euo pipefail

systemctl stop seatd.service 2>/dev/null || true
pkill -x seatd 2>/dev/null || true

for mod in hi3403_drm drm_shmem_helper drm_kms_helper drm drm_panel_orientation_quirks; do
    if lsmod | awk '{print $1}' | grep -qx "$mod"; then
        rmmod "$mod"
    fi
done

systemctl start lightdm.service
