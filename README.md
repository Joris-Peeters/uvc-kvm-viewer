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

Not yet functional.

## Building

TBD.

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