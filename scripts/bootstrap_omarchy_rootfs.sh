#!/usr/bin/env bash
set -euo pipefail

ROOT="${OMARCHY_ROOTFS:-/opt/omarchy_rootfs}"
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
  foot btop fastfetch neovim lazygit tmux starship eza fzf ripgrep fd bat zoxide \
  maplemono-nf-cn-basic ttf-jetbrains-mono-nerd-basic woff2-font-awesome noto-fonts adwaita-cursors \
  grim slurp wl-clipboard imagemagick wf-recorder

sed -i 's/^#en_US.UTF-8 UTF-8/en_US.UTF-8 UTF-8/' /etc/locale.gen
grep -q '^en_US.UTF-8 UTF-8' /etc/locale.gen || echo 'en_US.UTF-8 UTF-8' >> /etc/locale.gen
locale-gen
echo 'LANG=en_US.UTF-8' > /etc/locale.conf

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

cat << 'LUA' > /home/omarchy/.config/hypr/looknfeel.lua
hl.env("AQ_DRM_DEVICES", "/dev/dri/card0")

hl.config({
  xwayland = {
    enabled = false,
  },
  cursor = {
    no_hardware_cursors = true,
    sync_gsettings_theme = false,
  },
  decoration = {
    rounding = 8,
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
  },
})
LUA

chown omarchy:omarchy /home/omarchy/.config/hypr/monitors.lua /home/omarchy/.config/hypr/looknfeel.lua
CHROOT_EOF

echo "[bootstrap] Omarchy aarch64 rootfs ready at $ROOT"
