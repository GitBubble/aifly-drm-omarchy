#!/usr/bin/env bash
set -euo pipefail

ROOT="${OMARCHY_ROOTFS:-/opt/omarchy_rootfs}"
SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"

"$SCRIPT_DIR/load_drm.sh"
systemctl stop seatd.service 2>/dev/null || true
pkill -x seatd 2>/dev/null || true
umount -l "$ROOT/run/seatd.sock" 2>/dev/null || true
rm -f /run/seatd.sock
seatd -g video </dev/null >/dev/null 2>&1 &
SEATD_PID=$!

cleanup() {
    pkill -u 1000 2>/dev/null || true
    umount -l "$ROOT/run/seatd.sock" "$ROOT/run/systemd/journal" "$ROOT/run/dbus" 2>/dev/null || true
    for mp in "$ROOT/dev/pts" "$ROOT/dev" "$ROOT/sys" "$ROOT/proc"; do
        umount -l "$mp" 2>/dev/null || true
    done
    kill $SEATD_PID 2>/dev/null || true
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

mkdir -p "$ROOT/run/user/1000" "$ROOT/run/systemd/journal" "$ROOT/run/dbus"
chown 1000:1000 "$ROOT/run/user/1000"
chmod 700 "$ROOT/run/user/1000"
rm -f "$ROOT/run/seatd.sock" && touch "$ROOT/run/seatd.sock"
mount --bind /run/seatd.sock "$ROOT/run/seatd.sock"
if ! mountpoint -q "$ROOT/run/systemd/journal"; then
    mount --bind /run/systemd/journal "$ROOT/run/systemd/journal"
    mount --make-slave "$ROOT/run/systemd/journal"
fi
if ! mountpoint -q "$ROOT/run/dbus"; then
    mount --bind /run/dbus "$ROOT/run/dbus"
    mount --make-slave "$ROOT/run/dbus"
fi

chroot "$ROOT" /usr/bin/su - omarchy -c '
  export LANG=en_US.UTF-8
  export XDG_RUNTIME_DIR=/run/user/1000
  export OMARCHY_PATH=/usr/share/omarchy
  export PATH="/usr/share/omarchy/bin:/usr/local/bin:/usr/bin"
  export LIBSEAT_BACKEND=seatd
  export SEATD_SOCK=/run/seatd.sock
  export AQ_DRM_DEVICES=/dev/dri/card0
  exec dbus-run-session -- start-hyprland
'
