#!/usr/bin/env bash
# Install the Looking Glass Bridge Wayland fix.
# Usage: ./install.sh /path/to/extracted/LookingGlassBridge-folder
#   (the folder that contains the LookingGlassBridge binary)
set -euo pipefail

HERE="$(cd "$(dirname "$0")" && pwd)"
SRC="${1:-}"
DEST="$HOME/.local/opt/LookingGlassBridge"

die() { echo "error: $*" >&2; exit 1; }
step() { echo; echo "==> $*"; }

# --- Bridge location ---------------------------------------------------------
if [ -z "$SRC" ]; then
    [ -x "$DEST/LookingGlassBridge" ] || die "pass the folder containing the LookingGlassBridge binary, e.g. ./install.sh ~/LookingGlassBridge-2.6.3-Linux/LookingGlassBridge-2.6.3-Linux"
    SRC="$DEST"
fi
[ -x "$SRC/LookingGlassBridge" ] || die "no LookingGlassBridge binary in $SRC"

# --- Tools -------------------------------------------------------------------
for t in gcc kpackagetool6 kwriteconfig6; do
    command -v "$t" >/dev/null || die "missing '$t' (Arch: base-devel; KDE Plasma 6 provides the k* tools)"
done
[ -e /usr/include/X11/extensions/Xrandr.h ] || die "missing Xrandr headers (Arch: libxrandr, Debian/Ubuntu: libxrandr-dev, Fedora: libXrandr-devel)"

# --- Find the Looking Glass connector from its EDID --------------------------
step "Looking for the Looking Glass display"
LKG_OUTPUT=""
for e in /sys/class/drm/card*-*/edid; do
    [ -r "$e" ] || continue   # sysfs files report size 0, so no -s check
    if grep -aq "LKG-" "$e"; then
        conn="$(basename "$(dirname "$e")")"   # e.g. card1-DP-2
        LKG_OUTPUT="${conn#card*-}"            # -> DP-2
        echo "found Looking Glass on $LKG_OUTPUT ($e)"
        break
    fi
done
if [ -z "$LKG_OUTPUT" ]; then
    echo "Could not detect it automatically (is it plugged in and powered?)."
    read -rp "Enter its connector name (e.g. DP-2, HDMI-A-1): " LKG_OUTPUT
    LKG_OUTPUT="$(printf '%s' "$LKG_OUTPUT" | tr -cd 'A-Za-z0-9-')"
    [ -n "$LKG_OUTPUT" ] || die "no connector given"
fi

# --- Bridge + shim -----------------------------------------------------------
step "Installing Bridge to $DEST"
# Match the process name exactly (kernel truncates it to 15 chars) so we
# don't kill this script, whose own arguments contain "LookingGlassBridge".
pkill -x LookingGlassBri 2>/dev/null && sleep 1 || true
if [ "$SRC" != "$DEST" ]; then
    mkdir -p "$(dirname "$DEST")"
    rm -rf "$DEST"
    cp -a "$SRC" "$DEST"
fi

step "Building the EDID shim"
gcc -shared -fPIC -O2 -o "$DEST/lkg-edid-shim.so" "$HERE/lkg-edid-shim.c" -ldl -lXrandr -lX11

# --- Launcher + autostart ----------------------------------------------------
step "Installing launcher and autostart entry"
mkdir -p "$HOME/.local/bin" "$HOME/.config/autostart" "$HOME/.local/share/applications"
install -m 755 "$HERE/lkg-bridge" "$HOME/.local/bin/lkg-bridge"
# Desktop files can't expand $HOME, so write the absolute launcher path in.
for d in "$HOME/.config/autostart" "$HOME/.local/share/applications"; do
    sed "s|@LKG_LAUNCHER@|$HOME/.local/bin/lkg-bridge|" "$HERE/lkg-bridge.desktop" > "$d/lkg-bridge.desktop"
    chmod 644 "$d/lkg-bridge.desktop"
done
systemctl --user reset-failed 'app-lkg\x2dbridge@autostart.service' 2>/dev/null || true

# --- KWin script -------------------------------------------------------------
step "Installing the KWin fullscreen script (output: $LKG_OUTPUT)"
TMP="$(mktemp -d)"
cp -a "$HERE/kwin-script/lkg-fullscreen" "$TMP/"
sed -i "s/@LKG_OUTPUT@/$LKG_OUTPUT/" "$TMP/lkg-fullscreen/contents/code/main.js"
if kpackagetool6 --type=KWin/Script --show lkg-fullscreen >/dev/null 2>&1; then
    kpackagetool6 --type=KWin/Script -u "$TMP/lkg-fullscreen"
else
    kpackagetool6 --type=KWin/Script -i "$TMP/lkg-fullscreen"
fi
rm -rf "$TMP"
kwriteconfig6 --file kwinrc --group Plugins --key lkg-fullscreenEnabled true
if command -v qdbus6 >/dev/null; then
    qdbus6 org.kde.KWin /KWin reconfigure >/dev/null || true
fi

# --- udev rule (needs root) --------------------------------------------------
step "Installing the udev rule (sudo)"
sudo install -m 644 "$HERE/udev/70-looking-glass.rules" /etc/udev/rules.d/70-looking-glass.rules
sudo udevadm control --reload
sudo udevadm trigger

echo
echo "Done. Unplug and replug the Looking Glass USB cable, then run:"
echo "    lkg-bridge"
echo "Bridge will also start automatically at login."
