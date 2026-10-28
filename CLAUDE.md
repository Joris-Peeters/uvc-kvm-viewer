# CLAUDE.md

uvc-kvm-viewer is a Linux-native, low-latency viewer for USB KVM setups. Video comes from any
UVC capture card (V4L2). Keyboard and mouse go to the target over a serial port to a WCH CH9329,
or any device that speaks its protocol. It is meant to be packaged for the AUR first, then
maybe nixpkgs and Debian.

Status: early. Every module in `docs/architecture.md` exists and the app does what
`docs/design.md` describes, but it has only been tested with the hardware in `docs/hardware.md`.

## Stack and constraints

- C23, built with Meson. Build it warning-free with `-Wall -Wextra -Wconversion`.
- SDL3 handles the window, input, rendering and audio, on Wayland or X11.
- microui provides the GUI. It is vendored in `third_party/microui/` and built without our
  warning flags. `src/ui/ui.c` connects it to SDL.
- SDL3_ttf draws the text, using the Inter font from the path in the `font_path` Meson option.
  Do not use fontconfig.
- Use V4L2 and the serial port directly through the kernel interfaces. Do not use libv4l or
  GStreamer.
- libjpeg-turbo decodes MJPEG.
- inih reads the config files (`src/inidoc.c` adds the writer). Use the system library, not a
  vendored copy, and do not rely on its compile-time options.
- Do not add other runtime dependencies without discussing it first. Linux-only APIs are fine.

## Development

```sh
nix develop                 # or install: sdl3 sdl3_ttf Inter libjpeg-turbo inih meson ninja pkg-config
meson setup build -Dwerror=true
meson compile -C build
meson test -C build
./build/uvc-kvm-viewer
```

Run `nix develop` to also get `v4l2-ctl`, `lsusb`, `evtest` and `desktop-file-validate`.
It also sets `UVC_KVM_VIEWER_FONT`, which overrides `font_path` at run time. `nix build` makes
a package-style build.

`werror` is off by default so that distro builds do not break on new compiler warnings. Use it
during development.

The app ID is `xyz.jpsystems.uvc-kvm-viewer`. It names the .desktop file in `data/` and is the
Wayland app_id. Do not change it.

## Design and code layout

- `docs/design.md` is the spec: connect flow, session behaviour, shortcuts, overlays,
  settings and the config file. Keep it in sync when behaviour changes.
- `docs/architecture.md` gives the module map, layering rules and threads. Put new code
  where it says, and update the map when adding a module.

## Design goals

- **Latency comes first.** Always show the newest frame. Input must never wait on video.
- **Work with any capture card.** Never hard-code a format, size or frame rate. Use what the
  device offers, and prefer uncompressed video when the card can deliver it at the requested
  rate. USB 2.0 cards only manage MJPEG at full resolution.
- **Work with any CH9329 setup.** Any serial device and any baud rate the chip supports.
- **Never leave keys stuck on the target.** Release everything on focus loss, on mode
  switches and on exit.
- **Prefer stable device paths** (`/dev/v4l/by-id/…`, `/dev/serial/by-id/…`) over
  `/dev/videoN` and `/dev/ttyUSBN`.
- **Follow XDG** for configuration and data files.

## Testing with hardware

- `tools/list-capture-cards.sh` shows what every capture card can do.
- `tools/ch9329-config.py` shows and changes the CH9329 configuration.
- Loopback: plug the CH9329 (target) end into the development machine itself. Then check what
  arrives with `evtest` or `libinput debug-events`.
- `docs/hardware.md` records the devices that have been tested and how they behave.
  `docs/diy.md` is the user-facing setup guide. `docs/tools.md` documents the tools.
