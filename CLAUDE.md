# CLAUDE.md

uvc-kvm-viewer is a Linux-native, low-latency viewer for USB KVM setups. Video comes from any
UVC capture card (V4L2). Keyboard and mouse go to the target over a serial port to a WCH CH9329,
or any device that speaks its protocol. It is meant to be packaged for the AUR first, then
maybe nixpkgs and Debian.

Status: early. There is no application code yet.

## Stack and constraints

- C23, built with Meson. Build it warning-free with `-Wall -Wextra`.
- SDL3 handles the window, input, rendering and audio, on Wayland or X11.
- microui provides the GUI. It is vendored in `third_party/microui/`.
- Use V4L2 and the serial port directly through the kernel interfaces. Do not use libv4l or
  GStreamer.
- libjpeg-turbo decodes MJPEG.
- Do not add other runtime dependencies without discussing it first. Linux-only APIs are fine.

## Development

```sh
nix develop                 # or install: sdl3 libjpeg-turbo meson ninja pkg-config
meson setup build
meson compile -C build
meson test -C build
```

Run `nix develop` to also get `v4l2-ctl`, `lsusb` and `evtest`.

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
