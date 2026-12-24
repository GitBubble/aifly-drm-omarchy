#!/usr/bin/env bash
# SPDX-License-Identifier: MIT
set -euo pipefail

ROOT="${OMARCHY_ROOTFS:-/opt/omarchy_rootfs}"
SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
SESSION_TIMEOUT="${OMARCHY_SESSION_TIMEOUT:-0}"

"$SCRIPT_DIR/load_drm.sh"
systemctl stop seatd.service 2>/dev/null || true
umount -l "$ROOT/run/seatd.sock" 2>/dev/null || true
rm -f /run/seatd.sock
seatd -g video </dev/null >/dev/null 2>&1 &
SEATD_PID=$!

cleanup() {
    # 1. Gracefully exit Hyprland BEFORE unmounting /dev or /proc inside chroot
    if [[ -d "$ROOT/run/user/1000/hypr" ]]; then
        SIG_DIR="$(ls -td "$ROOT/run/user/1000/hypr"/*/ 2>/dev/null | head -n1 || true)"
        if [[ -n "$SIG_DIR" ]]; then
            SIG="$(basename "$SIG_DIR")"
            chroot "$ROOT" /usr/bin/su - omarchy -c "
              export XDG_RUNTIME_DIR=/run/user/1000
              export HYPRLAND_INSTANCE_SIGNATURE='$SIG'
              hyprctl dispatch 'hl.dsp.exit()' || hyprctl dispatch exit || true
            " 2>/dev/null || true
        fi
    fi
    for _ in 1 2 3 4 5; do
        pgrep -f "Hyprland --watchdog" >/dev/null 2>&1 || break
        sleep 0.25
    done
    # 2. Terminate any remaining helper processes strictly chrooted inside $ROOT
    for p in /proc/[0-9]*; do
        if [[ "$(readlink "$p/root" 2>/dev/null || true)" == "$ROOT" ]]; then
            kill -TERM "${p#/proc/}" 2>/dev/null || true
        fi
    done
    sleep 0.2
    # 3. Unmount FUSE portal and bind mounts cleanly
    umount -l "$ROOT/run/user/1000/doc" 2>/dev/null || true
    umount -l "$ROOT/home/omarchy/.gemini/antigravity-cli/brain" 2>/dev/null || true
    umount -l "$ROOT/run/omarchy-bridge" "$ROOT/run/seatd.sock" "$ROOT/run/systemd/journal" "$ROOT/run/dbus" 2>/dev/null || true
    for mp in "$ROOT/dev/pts" "$ROOT/dev" "$ROOT/sys" "$ROOT/proc"; do
        umount -l "$mp" 2>/dev/null || true
    done
    if [[ -n "${SEATD_PID:-}" ]]; then
        kill -TERM "$SEATD_PID" 2>/dev/null || true
    fi
    systemctl stop seatd.service 2>/dev/null || true
}
trap cleanup EXIT
sleep 0.4

mountpoint -q "$ROOT/proc" || mount -t proc proc "$ROOT/proc"
if ! mountpoint -q "$ROOT/sys"; then
    mount --rbind /sys "$ROOT/sys"
    mount --make-rslave "$ROOT/sys"
fi
if ! mountpoint -q "$ROOT/dev"; then
    mount --rbind /dev "$ROOT/dev"
    mount --make-rslave "$ROOT/dev"
fi
mountpoint -q "$ROOT/dev/pts" || mount -t devpts devpts "$ROOT/dev/pts"

# Enforce slave propagation invariant mechanically so host /dev/pts can never be unmounted
if findmnt -no PROPAGATION "$ROOT/dev" | grep -q "shared"; then
    echo "FATAL: $ROOT/dev is still shared-propagation; refusing to proceed." >&2
    exit 1
fi

mkdir -p /run/omarchy-bridge "$ROOT/run/omarchy-bridge" "$ROOT/run/user/1000" "$ROOT/run/systemd/journal" "$ROOT/run/dbus"
rm -rf "$ROOT/run/user/1000/hypr" "$ROOT/run/user/1000/wayland-"* "$ROOT/run/user/1000/omarchy-shell-"*
chmod 777 /run/omarchy-bridge
chown 1000:1000 "$ROOT/run/user/1000"
chmod 700 "$ROOT/run/user/1000"

rm -f "$ROOT/run/seatd.sock" && touch "$ROOT/run/seatd.sock"
mount --bind /run/seatd.sock "$ROOT/run/seatd.sock"

if ! mountpoint -q "$ROOT/run/omarchy-bridge"; then
    mount --bind /run/omarchy-bridge "$ROOT/run/omarchy-bridge"
    mount --make-slave "$ROOT/run/omarchy-bridge"
fi
if ! mountpoint -q "$ROOT/run/systemd/journal"; then
    mount --bind /run/systemd/journal "$ROOT/run/systemd/journal"
    mount --make-slave "$ROOT/run/systemd/journal"
fi
if ! mountpoint -q "$ROOT/run/dbus"; then
    mount --bind /run/dbus "$ROOT/run/dbus"
    mount --make-slave "$ROOT/run/dbus"
fi

if [[ -d /root/.gemini/antigravity-cli/brain ]]; then
    mkdir -p "$ROOT/home/omarchy/.gemini/antigravity-cli/brain"
    chown -R 1000:1000 "$ROOT/home/omarchy/.gemini"
    if ! mountpoint -q "$ROOT/home/omarchy/.gemini/antigravity-cli/brain"; then
        mount --bind /root/.gemini/antigravity-cli/brain "$ROOT/home/omarchy/.gemini/antigravity-cli/brain"
        mount -o remount,ro,bind "$ROOT/home/omarchy/.gemini/antigravity-cli/brain" 2>/dev/null || true
    fi
fi

if [[ "$SESSION_TIMEOUT" != "0" ]]; then
    timeout "$SESSION_TIMEOUT" chroot "$ROOT" /usr/bin/su - omarchy -c "
      export LANG=en_US.UTF-8
      export XDG_RUNTIME_DIR=/run/user/1000
      export OMARCHY_PATH=/usr/share/omarchy
      export PATH=/usr/local/bin:/usr/share/omarchy/bin:/usr/bin
      export LIBSEAT_BACKEND=seatd
      export SEATD_SOCK=/run/seatd.sock
      export AQ_DRM_DEVICES=/dev/dri/card0
      export NO_AT_BRIDGE=1
      export QSG_RENDER_LOOP=basic
      export OMARCHY_QS_BACKEND='${OMARCHY_QS_BACKEND:-software}'
      export OMARCHY_SESSION_ID=hi3403-fast
      mkdir -p ~/.local/state/omarchy
      printf '%s' \"\$OMARCHY_SESSION_ID\" > ~/.local/state/omarchy/background-intro.session-id
      /usr/local/bin/omarchy-models refresh >/dev/null 2>&1 || true
      exec dbus-run-session -- start-hyprland
    " || true
else
    chroot "$ROOT" /usr/bin/su - omarchy -c "
      export LANG=en_US.UTF-8
      export XDG_RUNTIME_DIR=/run/user/1000
      export OMARCHY_PATH=/usr/share/omarchy
      export PATH=/usr/local/bin:/usr/share/omarchy/bin:/usr/bin
      export LIBSEAT_BACKEND=seatd
      export SEATD_SOCK=/run/seatd.sock
      export AQ_DRM_DEVICES=/dev/dri/card0
      export NO_AT_BRIDGE=1
      export QSG_RENDER_LOOP=basic
      export OMARCHY_QS_BACKEND='${OMARCHY_QS_BACKEND:-software}'
      export OMARCHY_SESSION_ID=hi3403-fast
      mkdir -p ~/.local/state/omarchy
      printf '%s' \"\$OMARCHY_SESSION_ID\" > ~/.local/state/omarchy/background-intro.session-id
      /usr/local/bin/omarchy-models refresh >/dev/null 2>&1 || true
      exec dbus-run-session -- start-hyprland
    "
fi
