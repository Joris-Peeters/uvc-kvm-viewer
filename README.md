# uvc-kvm-viewer (Work In Progress)

A minimal, Linux-native, low-latency client for USB KVM devices, built on SDL3.

Video arrives over a standard UVC capture interface, and your keyboard and mouse input is sent
to the target over a serial link speaking the WCH CH9329 protocol.
No vendor SDKs, no Qt, no web stack: just SDL3 and the kernel's standard V4L2 and serial drivers.

## Supported hardware

I use an MS2130 capture card and a CH340+CH9329 cable, so this is what I am testing with.

The goal is to eventually support any device that combines a UVC capture interface with a
CH9329-protocol serial HID controller. Such devices include:

- Openterface Mini-KVM
- Openterface KVM-GO
- Sipeed NanoKVM-USB
- DezKVM
- DIY setups: any UVC HDMI capture card plus a USB-serial to CH9329 cable

## Status

Early, but complete: the connect panel, video, keyboard and mouse, paste, the toolbar and every
overlay in [docs/design.md](docs/design.md) are built. It has been tested with the hardware
listed in [docs/hardware.md](docs/hardware.md); other devices may need fixes.

## Building

You need a C23 compiler (GCC 13 or newer), Meson 1.4 or newer, Ninja, pkg-config, SDL3,
SDL3_ttf, libjpeg-turbo (3.0 or newer), inih and the [Inter](https://rsms.me/inter/) font.

```sh
meson setup build
meson compile -C build
meson test -C build
meson install -C build
```

The app loads Inter from the path in the `font_path` option. The default is
`/usr/share/fonts/inter/InterVariable.ttf`, where Arch's `inter-font` package puts it.
On other distributions, set it to wherever Inter is installed:

```sh
meson setup build -Dfont_path=/path/to/InterVariable.ttf
```

The `UVC_KVM_VIEWER_FONT` environment variable overrides this path at run time.

With Nix: `nix build` builds the package, and `nix develop` gives a development shell.

## Device permissions

Your user needs access to the video device (`/dev/video*`) and the serial device
(`/dev/ttyUSB*` or `/dev/ttyACM*`). Most desktop distros grant video access to the logged-in
user already. For serial access, either add yourself to the `dialout` group (`uucp` on Arch)
or install a udev rule.

**BRLTTY:** some distros ship the BRLTTY braille daemon, which grabs CH340 serial adapters.
If your serial device disappears right after plugging it in, disable or remove BRLTTY.

## Usage

TBD.

## License

TBD.