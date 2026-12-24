#!/usr/bin/env bash
# SPDX-License-Identifier: MIT
set -euo pipefail

ROOT="${OMARCHY_ROOTFS:-/opt/omarchy_rootfs}"

# Terminate any leftover chrooted Omarchy processes cleanly without touching host UIDs
for p in /proc/[0-9]*; do
    if [[ "$(readlink "$p/root" 2>/dev/null || true)" == "$ROOT" ]]; then
        kill -TERM "${p#/proc/}" 2>/dev/null || true
    fi
done
sleep 0.2

systemctl stop seatd.service 2>/dev/null || true
pkill -x seatd 2>/dev/null || true

for mod in hi3403_drm drm_shmem_helper drm_kms_helper drm drm_panel_orientation_quirks; do
    if lsmod | awk '{print $1}' | grep -qx "$mod"; then
        rmmod "$mod"
    fi
done

systemctl start lightdm.service
