## Sipeed NanoKVM-USB

**Summary:** uses the standard CH9329 serial protocol. It should work with the existing
CH9329 backend after a baud-rate change, and needs MJPEG capture support.

### Findings (from Sipeed's source, GPL-3.0)
- **HID protocol:** standard CH9329 framing (`57 AB <addr> <cmd> <len> <data> <sum>`) and the
  full CH9329 command set: `GET_INFO` 0x01, keyboard 0x02, media 0x03, abs mouse 0x04,
  rel mouse 0x05, custom HID 0x06, get/set config 0x08/0x09, USB strings 0x0A/0x0B,
  defaults 0x0C, reset 0x0F.
  - `browser/src/libs/device/proto.ts`
- **Baud rate:** default **57600** (not 9600 or 115200); selectable in the desktop app.
  - `browser/src/libs/device/serial-port.ts`, `desktop/src/renderer/src/jotai/device.ts`
- **USB-A switch:** physical slider on the device (H = host, T = target). No software
  control, so there is nothing to implement.
- **Host side:** enumerates as a "USB2 Video" capture device plus a "USB Serial" port.
  The spec lists MJPEG video. Capture is 1080p60 (Pro: 4K60), connected over USB 3.0.

### Unconfirmed
- Exact chips are not documented. Likely an MS21xx-class capture chip + CH340-type bridge +
  CH9329 (or an exact clone). **TODO:** record `lsusb` and `v4l2-ctl --list-formats-ext`.
- Whether it ships in CH9329 mode 0, which would cause the GNOME absolute-click issue.
  **TODO:** test clicks and read the mode with `GET_PARA_CFG`.

### Needed in the app
- [ ] Baud-rate probing (`GET_INFO` at 9600 / 57600 / 115200), or a 57600 default for this device
- [ ] MJPEG capture path
- [ ] Add its USB IDs to the known-devices table
- [ ] Apply the mode 2 fix if absolute clicks fail on GNOME

Sources: [NanoKVM-USB GitHub](https://github.com/sipeed/NanoKVM-USB) ·
[CNX Software](https://cnx-software.com/?p=145632) ·
[CNX Software (Pro)](https://www.cnx-software.com/?p=163504) ·
[StorageReview](https://www.storagereview.com/review/sipeed-nanokvm-usb-review-bridging-the-gap-between-host-and-target-machines)