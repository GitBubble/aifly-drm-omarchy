#!/usr/bin/env bash
# SPDX-License-Identifier: MIT
set -euo pipefail

ROOT="${OMARCHY_ROOTFS:-/opt/omarchy_rootfs}"
SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
ALARM_URL="${ALARM_URL:-https://mirrors.tuna.tsinghua.edu.cn/archlinuxarm/os/ArchLinuxARM-aarch64-latest.tar.gz}"

mkdir -p "$ROOT"
if [[ ! -x "$ROOT/usr/bin/pacman" ]]; then
    echo "[bootstrap] Downloading and extracting ArchLinuxARM aarch64 rootfs into $ROOT..."
    curl -fSL --retry 3 "$ALARM_URL" | tar -xzp -C "$ROOT"
fi

cleanup() {
    for mp in "$ROOT/dev/pts" "$ROOT/dev" "$ROOT/sys" "$ROOT/proc"; do
        umount -l "$mp" 2>/dev/null || true
    done
}
trap cleanup EXIT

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

rm -f "$ROOT/etc/resolv.conf"
cp /etc/resolv.conf "$ROOT/etc/resolv.conf"

cat << 'EOF' > "$ROOT/etc/pacman.d/mirrorlist"
Server = https://arm-stable-mirror.omarchy.org/$arch/$repo
EOF

cat << 'EOF' > "$ROOT/etc/pacman.conf"
[options]
HoldPkg     = pacman glibc
Architecture = aarch64
Color
ParallelDownloads = 5
DisableSandbox
SigLevel    = Optional TrustAll
LocalFileSigLevel = Optional

[omarchy]
Server = https://pkgs.omarchy.org/stable/$arch

[core]
Include = /etc/pacman.d/mirrorlist

[extra]
Include = /etc/pacman.d/mirrorlist

[alarm]
Include = /etc/pacman.d/mirrorlist
EOF

chroot "$ROOT" /usr/bin/env -i \
  HOME=/root TERM=xterm-256color PATH=/usr/local/sbin:/usr/local/bin:/usr/bin \
  http_proxy="${http_proxy:-}" https_proxy="${https_proxy:-}" \
  /bin/bash -e << 'CHROOT_EOF'
pacman-key --init
pacman-key --populate archlinuxarm
pacman -Sy --noconfirm archlinuxarm-keyring omarchy-keyring
pacman-key --populate

sed -i 's/^SigLevel.*/SigLevel = Required DatabaseOptional/' /etc/pacman.conf

pacman -Syu --noconfirm --needed \
  --ignore linux-aarch64,linux-firmware,linux-firmware-whence,linux-firmware-marvell,linux-firmware-qcom,linux-firmware-amdgpu,linux-firmware-nvidia,linux-firmware-intel,uboot-raspberrypi \
  sudo mesa \
  omarchy omarchy-themes-backgrounds omarchy-tiny-background \
  omarchy-hyprland-titlebars omarchy-nvim \
  hyprland aquamarine quickshell \
  qt6-base qt6-declarative qt6-svg qt6-wayland qt6-imageformats qtengine \
  fcitx5 fcitx5-chinese-addons fcitx5-gtk fcitx5-qt socat python-gobject \
  foot btop fastfetch neovim lazygit tmux starship eza fzf ripgrep fd bat zoxide \
  maplemono-nf-cn-basic ttf-jetbrains-mono-nerd-basic woff2-font-awesome noto-fonts adwaita-cursors \
  grim slurp wl-clipboard imagemagick wf-recorder

sed -i 's/^#en_US.UTF-8 UTF-8/en_US.UTF-8 UTF-8/' /etc/locale.gen
grep -q '^en_US.UTF-8 UTF-8' /etc/locale.gen || echo 'en_US.UTF-8 UTF-8' >> /etc/locale.gen
locale-gen
echo 'LANG=en_US.UTF-8' > /etc/locale.conf
dbus-uuidgen --ensure=/etc/machine-id
mkdir -p /var/lib/dbus && ln -snf /etc/machine-id /var/lib/dbus/machine-id

# Align host Ubuntu/Debian video group GID=44 for /run/seatd.sock & /dev/dri/card0
getent group 44 >/dev/null || groupadd -g 44 hostvideo
if id alarm >/dev/null 2>&1 && ! id omarchy >/dev/null 2>&1; then
    usermod -l omarchy -d /home/omarchy -m alarm
    groupmod -n omarchy alarm 2>/dev/null || true
elif ! id omarchy >/dev/null 2>&1; then
    useradd -m -u 1000 -s /bin/bash omarchy
fi
G44=$(getent group 44 | cut -d: -f1)
usermod -aG "wheel,video,render,seat,input,$G44" omarchy
echo "omarchy ALL=(ALL) NOPASSWD: ALL" > /etc/sudoers.d/omarchy
chmod 440 /etc/sudoers.d/omarchy

cp -a /etc/skel/. /home/omarchy/
chown -R omarchy:omarchy /home/omarchy

su - omarchy -c '
  export LANG=en_US.UTF-8
  export OMARCHY_PATH=/usr/share/omarchy
  export PATH="/usr/share/omarchy/bin:/usr/local/bin:/usr/bin"
  export OMARCHY_SETUP_CONTEXT=install
  export OMARCHY_THEME_HEADLESS=1
  mkdir -p ~/.config/omarchy/themes ~/.local/state/omarchy/done ~/.config/btop/themes
  omarchy-theme-set "Tokyo Night" || omarchy-theme-set "tokyo-night"
  omarchy-theme-set-qt || true
  [ -e "$HOME/.local/state/omarchy/current/theme/btop.theme" ] && \
    ln -snf "$HOME/.local/state/omarchy/current/theme/btop.theme" ~/.config/btop/themes/current.theme
  touch ~/.local/state/omarchy/done/first-run-user
  touch ~/.local/state/omarchy/software-rendering-noticed
  timeout 15 nvim --headless "+qa" 2>/dev/null || true
'

cat << 'LUA' > /home/omarchy/.config/hypr/monitors.lua
omarchy_monitor_panel_settings = false
hl.monitor({ output = "HDMI-A-1", mode = "1920x1080@60", position = "0x0", scale = 1 })
hl.env("GDK_SCALE", "1")
LUA

cat << 'LUA' > /home/omarchy/.config/hypr/input.lua
hl.config({
  input = {
    sensitivity = 0.0,
    accel_profile = "flat",
  },
})
LUA

cat << 'LUA' > /home/omarchy/.config/hypr/autostart.lua
hl.on("hyprland.start", function()
  hl.exec_cmd("sleep 1.2 && fcitx5 -d --replace >/dev/null 2>&1")
end)
LUA

cat << 'LUA' > /home/omarchy/.config/hypr/looknfeel.lua
hl.env("AQ_DRM_DEVICES", "/dev/dri/card0")
hl.env("LP_NUM_THREADS", "4")
hl.env("NO_AT_BRIDGE", "1")
hl.env("XMODIFIERS", "@im=fcitx")
hl.env("QT_IM_MODULE", "fcitx")
hl.env("OMARCHY_SESSION_ID", "hi3403-fast")
hl.env("PATH", "/usr/local/bin:/usr/share/omarchy/bin:/usr/bin")

hl.config({
  xwayland = {
    enabled = false,
  },
  animations = {
    enabled = false,
  },
  cursor = {
    -- Enable hardware DRM_PLANE_TYPE_CURSOR fast-path in hi3403_drm v2.2
    -- so 60Hz mouse movement triggers ZERO llvmpipe OpenGL render passes!
    no_hardware_cursors = 0,
    use_cpu_buffer = 1,
    sync_gsettings_theme = false,
    hide_on_key_press = false,
    hide_at_startup = false,
    inactive_timeout = 0,
  },
  render = {
    cm_enabled = false,
    cm_auto_hdr = 0,
  },
  debug = {
    damage_tracking = 2,
  },
  decoration = {
    rounding = 0,
    dim_inactive = false,
    blur = {
      enabled = false,
    },
    shadow = {
      enabled = false,
    },
  },
  misc = {
    startup_hold_layer = "",
    disable_hyprland_logo = true,
    animate_manual_resizes = false,
    animate_mouse_windowdragging = false,
  },
})

o.window("^(org\\.omarchy\\.btop|org\\.omarchy\\.terminal)$", {
  tag = "-floating-window",
  tile = true,
})

hl.window_rule({
  match = { class = ".*" },
  opacity = "1.0 override 1.0 override",
})
LUA

echo "foot.desktop" > /etc/xdg/xdg-terminals.list
echo "foot.desktop" > /home/omarchy/.config/xdg-terminals.list
sed -i 's/^font=.*/font=JetBrainsMono Nerd Font:size=9.5,Maple Mono NF CN:size=9.5/' /home/omarchy/.config/foot/foot.ini 2>/dev/null || true

mkdir -p /etc/omarchy /home/omarchy/.config/fcitx5 /home/omarchy/.config/omarchy
printf 'INPUT_METHOD=pinyin\n' > /etc/omarchy/input-method
cat << 'FCITX' > /home/omarchy/.config/fcitx5/profile
[Groups/0]
Name=Default
Default Layout=us
DefaultIM=pinyin

[Groups/0/Items/0]
Name=keyboard-us
Layout=

[Groups/0/Items/1]
Name=pinyin
Layout=

[GroupOrder]
0=Default
FCITX

cat << 'SHELLJSON' > /home/omarchy/.config/omarchy/shell.json
{
  "version": 1,
  "idle": { "screensaver": 600, "lock": 900 },
  "bar": {
    "position": "top",
    "background": "none",
    "layout": {
      "left": [{ "id": "omarchy.menu" }, { "id": "omarchy.workspaces" }],
      "centerBegin": [{ "id": "omarchy.indicators" }],
      "center": [{ "id": "omarchy.clock", "format": "dddd HH:mm" }],
      "centerEnd": [],
      "right": [{ "id": "omarchy.agents" }, { "id": "omarchy.monitor" }, { "id": "omarchy.keyboard-layout" }]
    }
  },
  "dock": {
    "position": "bottom",
    "visibility": "always",
    "background": "auto",
    "pinned": ["omarchy-agent", "Activity Monitor", "omarchy-terminal", "omarchy-launch-editor"]
  },
  "disabledPlugins": [
    "omarchy.audio", "omarchy.battery", "omarchy.bluetooth", "omarchy.camera",
    "omarchy.dev-gallery", "omarchy.disk-speedtest", "omarchy.dropbox", "omarchy.elsewhen",
    "omarchy.emojis", "omarchy.fingerprint", "omarchy.idle", "omarchy.local-models",
    "omarchy.lock", "omarchy.media", "omarchy.mv7plus", "omarchy.network",
    "omarchy.nightlight", "omarchy.polkit", "omarchy.power", "omarchy.reminders",
    "omarchy.remote-session", "omarchy.speedtest", "omarchy.system-update",
    "omarchy.tailscale", "omarchy.weather", "omarchy.wifiqr"
  ],
  "plugins": []
}
SHELLJSON

chown -R omarchy:omarchy /home/omarchy/.config
su - omarchy -c 'OMARCHY_PATH=/usr/share/omarchy omarchy-input-method configure --defaults || true'
CHROOT_EOF

if [[ -d "$SCRIPT_DIR/chroot-bin" ]]; then
    install -m 0755 "$SCRIPT_DIR/chroot-bin/"* "$ROOT/usr/local/bin/"
fi
if [[ -f "$SCRIPT_DIR/omarchy-fastboot/apply_fastboot_patches.py" ]]; then
    python3 "$SCRIPT_DIR/omarchy-fastboot/apply_fastboot_patches.py" "$ROOT"
fi

echo "[bootstrap] Omarchy aarch64 Agent OS rootfs ready at $ROOT"
