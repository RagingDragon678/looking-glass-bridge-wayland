# Looking Glass Bridge on Wayland (KDE Plasma)

Makes **Looking Glass Bridge** work under a **Wayland** session on Linux, so a
Looking Glass display (tested with the **Looking Glass Go**) is detected,
loads its own calibration, and renders holograms correctly.

If Bridge's tray menu says **"0 devices connected"** on Wayland, or holograms
look dark/doubled when viewed straight on, this is for you.

> Unofficial community fix. Not affiliated with or supported by Looking Glass
> Factory. Bridge itself is proprietary and is **not** included here. Download
> it from Looking Glass.

## The problem

Bridge identifies a Looking Glass by reading the monitor's **EDID** through
X11/RandR. The device's calibration is stored inside the EDID too (in the
serial-number field, base64-encoded). Under Wayland, Bridge runs on
**XWayland**, which does not expose EDID data, so Bridge sees anonymous
monitors (`EDID=no` in its log), finds no device, and loads no calibration.

A second, subtler problem: Bridge asks for its render window to be
**maximized** rather than fullscreen. On KDE Plasma that leaves the window a few
pixels short of the panel's height (1440x2538 instead of 1440x2560 on the Go).
Lenticular rendering needs every pixel to line up with the lens, so the views
shift and the "flip zone" lands in the centre of the display.

## The fix

| Piece | What it does |
|---|---|
| `lkg-edid-shim.c` | `LD_PRELOAD` library. Intercepts Bridge's RandR EDID calls (`XRRListOutputProperties`, `XRRQueryOutputProperty`, `XRRGetOutputProperty`) and answers with the real EDID the kernel exposes at `/sys/class/drm/card*-<output>/edid`. Untouched when the X server does provide an EDID. |
| `kwin-script/lkg-fullscreen` | KWin script that makes Bridge's render window (an X11 window with no class or title) true fullscreen on the Looking Glass output. |
| `udev/70-looking-glass.rules` | Lets the logged-in user access the device over USB/HID without root. |
| `lkg-bridge` + `lkg-bridge.desktop` | Launcher that always starts Bridge with the shim, plus an autostart entry. |

## Install

1. Download Looking Glass Bridge for Linux from Looking Glass and run its
   installer. It extracts fine on non-Ubuntu distros even if its dependency
   step fails (it only knows `apt`/`dnf`). Answer **No** if it asks to
   uninstall previous versions, or it may delete the copy it just extracted.
2. Install build tools and headers:
   - Arch / CachyOS: `sudo pacman -S --needed base-devel libxrandr libappindicator`
   - Fedora: `sudo dnf install gcc libXrandr-devel`
   - Debian / Ubuntu: `sudo apt install build-essential libxrandr-dev`
3. With the Looking Glass plugged in:
   ```
   git clone https://github.com/RagingDragon678/looking-glass-bridge-wayland
   cd looking-glass-bridge-wayland
   ./install.sh /path/to/LookingGlassBridge-2.6.3-Linux/LookingGlassBridge-2.6.3-Linux
   ```
   The script copies Bridge to `~/.local/opt/LookingGlassBridge`, builds the
   shim, detects which connector the Looking Glass is on, installs and enables
   the KWin script, the launcher, the autostart entry and the udev rule.
4. Unplug/replug the Looking Glass USB cable and run `lkg-bridge`.

## Check it worked

- Terminal: `[lkg-shim] serving 256-byte EDID from /sys/class/drm/card1-DP-2/edid`
- Tray: **1 device connected**, with your display listed.
- Bridge log shows your unit's serial and calibration:
  ```
  grep -A8 'Calibration State Changed' ~/.lgf/Bridge*/logs/*.log | tail -10
  ```
- While casting (e.g. from [Blocks](https://blocks.glass)), the render window
  is exactly the panel size:
  ```
  xwininfo -root -tree | grep -E '\+[0-9]+\+0'   # look for 1440x2560 on the Go
  ```

## Tested on

- CachyOS, KDE Plasma 6.8 (Wayland only), AMD Radeon RX 7700 XT
- Looking Glass Bridge 2.6.3 (Linux build)
- Looking Glass Go (`LKG-E…`, USB ID `05df:16c0`)

Other Looking Glass models should work with the shim as-is; the udev rule may
need their USB product ID (`lsusb`). Other desktops (GNOME etc.) will need their
own way of forcing Bridge's window fullscreen; the KWin script is Plasma-only.

## Troubleshooting

- **"cannot be preloaded"**: the shim `.so` wasn't built where the launcher expects
  it. Re-run `install.sh`.
- **Still "0 devices connected"**: check the Looking Glass's EDID is visible:
  `grep -a LKG- /sys/class/drm/card*-*/edid`. Check USB access:
  `getfacl /dev/bus/usb/<bus>/<dev>` should list your user.
- **Hologram dark/doubled in the centre**: the window isn't full size. Check with
  `xwininfo`, and that **Looking Glass Fullscreen** is enabled in
  System Settings → Window Management → KWin Scripts. If you moved the display to a
  different port, re-run `install.sh`.
- **Updating Bridge**: re-run `install.sh` pointing at the new version's folder.

## Uninstall

```
pkill -x LookingGlassBri
rm -rf ~/.local/opt/LookingGlassBridge ~/.local/bin/lkg-bridge \
       ~/.config/autostart/lkg-bridge.desktop ~/.local/share/applications/lkg-bridge.desktop
kpackagetool6 --type=KWin/Script -r lkg-fullscreen
sudo rm /etc/udev/rules.d/70-looking-glass.rules
```

## License

MIT. See `LICENSE`. Covers only the files in this repository, not Looking Glass Bridge.

## Credits

Developed with help from Claude (Anthropic): reverse-engineering Bridge's display
detection, writing the shim, KWin script and installer. Tested on real hardware
(Looking Glass Go, CachyOS / Plasma 6.8). Review the code before running it, as
with anything you LD_PRELOAD.
