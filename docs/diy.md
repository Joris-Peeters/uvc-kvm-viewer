# DIY USB KVM

You only need two things to build your own USB KVM: something to get the video output of your target into your PC and a way to get keyboard and mouse data (HID) into your target.

Both parts are cheap and widely sold on AliExpress, Amazon and similar shops. Neither needs a
driver on the host or the target.

## Capture card

Any USB HDMI capture card that works as a webcam will do. Linux calls this UVC (USB Video
Class). Almost every cheap "HDMI to USB" capture dongle is UVC. To see what a card can do,
plug it in and run `tools/list-capture-cards.sh` (see [tools.md](tools.md)).

### USB 2.0 or USB 3.0

The main difference between cards is the USB generation. That decides whether you get raw
(uncompressed) video or only compressed MJPEG at full resolution.

| | USB 2.0 card (e.g. MacroSilicon MS2109) | USB 3.0 card (e.g. MS2130) |
|---|---|---|
| 1080p MJPEG | up to 60 fps | up to 60 fps |
| 1080p raw (YUYV) | **5 fps** | up to 60 fps |
| Raw at 60 fps | no; 30 fps at 640x480 / 720x480 at most | any listed resolution |
| Picture | slight JPEG artifacts on fine text | lossless 4:2:2 in raw mode |
| Price | lowest | a bit more |

USB 2.0 cannot carry raw 1080p video ([why](hardware.md#usb2-card-macrosilicon-ms2109-534d2109)).
That is why USB 2.0 cards compress to MJPEG. uvc-kvm-viewer handles both: it uses raw video when the card
can deliver the requested frame rate, and MJPEG otherwise.

A USB 2.0 card with MJPEG is perfectly usable for a KVM. Pick a USB 3.0 card if you want the
sharpest text, and plug it into a USB 3.0 port. A USB 3.0 card in a USB 2.0 port has the same
limits as a USB 2.0 card.

The listing alone does not tell you which generation you have, because some USB 2.0 cards are
sold with blue "USB 3.0" connectors. Check the link speed that `tools/list-capture-cards.sh`
prints: 480 Mbit/s is USB 2.0, 5000 Mbit/s is USB 3.0.

### Other tips

- Set the target's display output to a resolution and refresh rate the card lists, ideally
  1920x1080 at 60 Hz. Cards accept other input modes and scale them, but a matching mode gives
  the sharpest picture.
- HDMI audio from the target shows up as a separate USB sound card. uvc-kvm-viewer can play
  it back.
- See [hardware.md](hardware.md#capture-cards) for the full capabilities of the tested cards.

## CH9329 cable

The keyboard and mouse side is a "USB to USB keyboard/mouse" cable built around two chips:

- **Host end:** a USB-serial adapter, usually a WCH CH340. It appears on the host as a serial
  port, `/dev/ttyUSB0` or `/dev/ttyACM0`. Other adapters, such as CP2102 or FTDI, work just
  as well.
- **Target end:** a WCH CH9329. It turns commands from the serial port into a real USB
  keyboard and mouse that the target sees. No software is needed on the target, and it also
  works in the BIOS/UEFI setup and bootloaders.

You can also build one yourself from a CH9329 module and any USB-to-TTL adapter. Connect
TX to RX, RX to TX, and GND to GND. Power the CH9329 from 5 V: at 3.3 V it cannot run at
115200 baud.

To tell the ends apart, plug one end into your PC and run `ls /dev/serial/by-id/`. If a new
entry appears, that is the host end. The target end instead shows up as a keyboard called
`WCH UART TO KB-MS` in `/dev/input/by-id/`.

### Configuration

The CH9329 has a **work mode**, which sets what the target sees, and a **serial mode**, which
sets how the host talks to it. Both are stored in the chip's flash, along with the baud rate.
[hardware.md](hardware.md#datasheet-facts-that-matter-ch9329ds1-v11) lists all modes.

Cables ship in work mode 0 at **9600 baud**. We recommend changing this to:

- **Work mode 2:** keyboard, media keys, and relative and absolute mouse. Mode 0 adds a vendor
  "custom HID" device and doesn't always work on Linux. WCH also recommends mode 2 for Linux,
  Android and macOS targets.
- **115200 baud.** Every mouse movement is a serial packet. At 9600 baud the link carries
  fewer than 75 absolute-mouse updates per second, which makes the pointer feel sluggish.
  At 115200 it carries about 880.

The serial mode must stay at 0 (protocol mode), which is the factory default.
uvc-kvm-viewer works at any baud rate as long as you set the same rate in its configuration.

You can change the settings from Linux, without the vendor's Windows tool. Plug in both ends
of the cable and run:

```sh
tools/ch9329-config.py configure
```

See [tools.md](tools.md#ch9329-configpy) for all options, factory reset and safety notes.

### Permissions

Your user needs access to the serial port. See
[the README](../README.md#device-permissions).
