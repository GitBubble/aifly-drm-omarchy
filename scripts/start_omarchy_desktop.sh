#!/usr/bin/env bash
# SPDX-License-Identifier: MIT
set -euo pipefail

ROOT="${OMARCHY_ROOTFS:-/opt/omarchy_rootfs}"
SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
REPO_DIR="$(cd "$SCRIPT_DIR/.." && pwd)"
SESSION_TIMEOUT="${OMARCHY_SESSION_TIMEOUT:-0}"

"$SCRIPT_DIR/load_drm.sh"

# Re-arm seamless TDE splash preservation across initial blank compositor frames
[[ -w /sys/module/hi3403_drm/parameters/preserve_splash ]] && echo Y > /sys/module/hi3403_drm/parameters/preserve_splash || true

# Instant Hardware TDE (ot_tde) 5K->1080p Wallpaper Resize + 2.85 GiB/s GFBG0 2-Buf DMA Scanout!
TDE_BIN="$REPO_DIR/tools/hi3403_tde_wallpaper"
[[ -x "$TDE_BIN" ]] || TDE_BIN="/opt/hi3403_drm/hi3403_tde_wallpaper"
if [[ -x "$TDE_BIN" ]]; then
    mkdir -p "$ROOT/home/omarchy/.cache/omarchy"
    TDE_BMP="$ROOT/home/omarchy/.cache/omarchy/tde-wallpaper-1080p.bmp"
    CUR_LINK="$(readlink "$ROOT/home/omarchy/.local/state/omarchy/current/background" 2>/dev/null || true)"
    if [[ -n "$CUR_LINK" && "$CUR_LINK" != "/home/omarchy/.cache/omarchy/tde-wallpaper-1080p.bmp" ]]; then
        printf '%s\n' "$CUR_LINK" > "$ROOT/home/omarchy/.cache/omarchy/source-background"
    fi
    SRC_REL="$(cat "$ROOT/home/omarchy/.cache/omarchy/source-background" 2>/dev/null || echo "/home/omarchy/.local/state/omarchy/current/theme/backgrounds/0-liftoff.webp")"
    SRC_HOST="${ROOT}${SRC_REL}"
    if [[ -f "$SRC_HOST" ]]; then
        "$TDE_BIN" "$SRC_HOST" "$TDE_BMP" >/dev/null 2>&1 || true
        if [[ -f "$TDE_BMP" ]]; then
            chown 1000:1000 "$TDE_BMP" "$TDE_BMP.sig" "$ROOT/home/omarchy/.cache/omarchy/source-background" 2>/dev/null || true
            ln -snf "/home/omarchy/.cache/omarchy/tde-wallpaper-1080p.bmp" "$ROOT/home/omarchy/.local/state/omarchy/current/background"
        fi
    fi
fi

umount -l "$ROOT/run/seatd.sock" 2>/dev/null || true
rm -f /run/seatd.sock
seatd -g video </dev/null >/dev/null 2>&1 &
SEATD_PID=$!

cleanup() {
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
        pgrep -x Hyprland >/dev/null 2>&1 || break
        sleep 0.2
    done
    for p in /proc/[0-9]*; do
        if [[ "$(readlink "$p/root" 2>/dev/null || true)" == "$ROOT" ]]; then
            kill -TERM "${p#/proc/}" 2>/dev/null || true
        fi
    done
    sleep 0.15
    umount -l "$ROOT/run/user/1000/doc" 2>/dev/null || true
    umount -l "$ROOT/home/omarchy/.gemini/antigravity-cli/brain" 2>/dev/null || true
    umount -l "$ROOT/run/omarchy-bridge" "$ROOT/run/seatd.sock" "$ROOT/run/systemd/journal" "$ROOT/run/dbus" 2>/dev/null || true
    for mp in "$ROOT/dev/pts" "$ROOT/dev" "$ROOT/sys" "$ROOT/proc"; do
        umount -l "$mp" 2>/dev/null || true
    done
    if [[ -n "${SEATD_PID:-}" ]]; then
        kill -TERM "$SEATD_PID" 2>/dev/null || true
    fi
}
trap cleanup EXIT

for _ in $(seq 1 40); do
    [[ -S /run/seatd.sock ]] && break
    sleep 0.01
done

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

if findmnt -no PROPAGATION "$ROOT/dev" | grep -q "shared"; then
    echo "FATAL: $ROOT/dev is still shared-propagation; refusing to proceed." >&2
    exit 1
fi

mkdir -p /run/omarchy-bridge "$ROOT/run/omarchy-bridge" "$ROOT/run/user/1000" "$ROOT/run/systemd/journal" "$ROOT/run/dbus"
rm -rf "$ROOT/run/user/1000/hypr" "$ROOT/run/user/1000/quickshell" "$ROOT/run/user/1000/wayland-"* "$ROOT/run/user/1000/omarchy-shell-"*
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
    if ! mountpoint -q "$ROOT/home/omarchy/.gemini/antigravity-cli/brain"; then
        mount --bind /root/.gemini/antigravity-cli/brain "$ROOT/home/omarchy/.gemini/antigravity-cli/brain"
        mount -o remount,ro,bind "$ROOT/home/omarchy/.gemini/antigravity-cli/brain" 2>/dev/null || true
    fi
fi

LAUNCH_CMD="
  export HOME=/home/omarchy
  export USER=omarchy
  export LOGNAME=omarchy
  export LANG=en_US.UTF-8
  export XDG_RUNTIME_DIR=/run/user/1000
  export XDG_CONFIG_HOME=/home/omarchy/.config
  export XDG_CACHE_HOME=/home/omarchy/.cache
  export XDG_DATA_HOME=/home/omarchy/.local/share
  export XDG_STATE_HOME=/home/omarchy/.local/state
  export OMARCHY_PATH=/usr/share/omarchy
  export PATH=/usr/local/bin:/usr/share/omarchy/bin:/usr/bin
  export LIBSEAT_BACKEND=seatd
  export SEATD_SOCK=/run/seatd.sock
  export AQ_DRM_DEVICES=/dev/dri/card0
  export NO_AT_BRIDGE=1
  export XMODIFIERS=@im=fcitx
  export QT_IM_MODULE=fcitx
  export QSG_RENDER_LOOP=basic
  export QML_DISK_CACHE=qmlc-read,qmlc-write
  export QML_FORCE_DISK_CACHE=1
  export OMARCHY_QS_BACKEND='${OMARCHY_QS_BACKEND:-software}'
  export OMARCHY_SESSION_ID=hi3403-fast
  cd /home/omarchy
  mkdir -p ~/.local/state/omarchy
  printf '%s' \"\$OMARCHY_SESSION_ID\" > ~/.local/state/omarchy/background-intro.session-id
  if [[ -f /etc/dbus-1/session-hi3403-fast.conf ]]; then
    exec dbus-run-session --config-file=/etc/dbus-1/session-hi3403-fast.conf -- start-hyprland
  else
    exec dbus-run-session -- start-hyprland
  fi
"

if [[ "$SESSION_TIMEOUT" != "0" ]]; then
    timeout "$SESSION_TIMEOUT" chroot --userspec=1000:1000 --groups=wheel,video,render,seat,input,hostvideo "$ROOT" /bin/bash -c "$LAUNCH_CMD" || true
else
    chroot --userspec=1000:1000 --groups=wheel,video,render,seat,input,hostvideo "$ROOT" /bin/bash -c "$LAUNCH_CMD"
fi
