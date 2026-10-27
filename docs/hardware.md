# Tested hardware

Findings from the development hardware, all bought on AliExpress. They were collected on
2026-10-26 on Linux 7.2 with the stock `uvcvideo`, `snd-usb-audio`, `ch341` and `hid-generic`
drivers. The commands to reproduce them are at the end.

| Device | USB ID | Link | Linux nodes |
|---|---|---|---|
| USB2 HDMI capture card (MS2109) | `534d:2109` | High-speed, 480 Mbit/s | `/dev/videoN` ×2, ALSA card `MS2109`, `hidraw` |
| USB3 HDMI capture card (MS2130-class) | `345f:2130` | SuperSpeed, 5 Gbit/s | `/dev/videoN` ×2, ALSA card `Video`, `hidraw` |
| CH340 (host end of the HID cable) | `1a86:7523` | Full-speed, 12 Mbit/s | `/dev/ttyUSB0` |
| CH9329 (target end of the HID cable) | `1a86:e329` (`e129` in work mode 0) | Full-speed, 12 Mbit/s | 4× HID (keyboard, media keys, 2× mouse) |

## Capture cards

Both cards are plain UVC 1.00 devices with no vendor driver. Each one exposes:

- a video streaming interface. This is the first `/dev/videoN`, `video-index0` in `by-id`.
- a second `/dev/videoN` that only carries metadata (`Metadata Capture`, no
  `Video Capture`). Skip it.
- a UAC1 audio capture interface for HDMI audio.
- a vendor HID interface (interface 4, usage page `0xFF00`, 8-byte feature report). Vendor
  tools use it for firmware and register access. The viewer does not need it.

Stable paths:

```
/dev/v4l/by-id/usb-MACROSILICON_USB_Video-video-index0
/dev/v4l/by-id/usb-UltraSemi_USB3_Video_20210623-video-index0
```

When opened, both cards default to MJPG 1920x1080 at 30 fps. The driver reports colorspace
sRGB, transfer function Rec. 709, YCbCr encoding BT.601 and full-range quantization. This is
what the devices claim, not a measurement.

### USB2 card: MacroSilicon MS2109 (`534d:2109`)

- Strings: manufacturer `MACROSILICON`, product `USB Video`, no serial number, bcdDevice
  21.00, 500 mA.
- Video uses an isochronous endpoint (EP 3 IN). Alt settings 1, 2 and 3 carry 800 B,
  2×1024 B and 3×1024 B per 125 µs microframe.
- The formats are MJPG (index 1, preferred) and YUYV (index 2).

| Size | MJPG fps | YUYV fps |
|---|---|---|
| 1920x1080 | 60, 30, 25, 20, 10 | 5 |
| 1600x1200 | 60, 30, 25, 20, 10 | 5 |
| 1360x768 | 60, 30, 25, 20, 10 | 8 |
| 1280x1024 | 60, 30, 25, 20, 10 | 8 |
| 1280x960 | 60, 30, 25, 20, 10 | 8 |
| 1280x720 | 60, 50, 30, 20, 10 | 10 |
| 1024x768 | 60, 50, 30, 20, 10 | 10 |
| 800x600 | 60, 50, 30, 20, 10 | 20, 10, 5 |
| 720x576 | 60, 50, 30, 20, 10 | 25, 20, 10, 5 |
| 720x480 | 60, 50, 30, 20, 10 | 30, 20, 10, 5 |
| 640x480 | 60, 50, 30, 20, 10 | 30, 20, 10, 5 |

**Why YUYV is so slow.** The largest isochronous setting moves 3 × 1024 B per microframe,
which is 24.6 MB/s. A 1080p YUYV frame is 1920 × 1080 × 2 = 4 147 200 B. That gives a
ceiling of about 5.9 fps, and the card advertises 5. Every YUYV rate in the table sits just
under this bandwidth limit. Raw 1080p over USB2 is therefore impossible, and MJPEG is the
only usable mode at full resolution.

- Controls: brightness −128..127 (default −11), contrast 0..255 (default 148), saturation
  0..255 (default 180), hue −128..127 (default 0).
- Audio: the descriptor claims 1 channel at 96 kHz, 16-bit. ALSA exposes it as **2 channels,
  48 kHz, S16_LE** (card `MS2109`), so the kernel's quirk for this chip is active.
  Applications should use what ALSA reports.

### USB3 card: MS2130-class, "UltraSemi USB3 Video" (`345f:2130`)

- Strings: manufacturer `UltraSemi`, product `USB3 Video`, serial `20210623`, bcdDevice
  31.00, 512 mA. It uses vendor ID `0x345f` rather than MacroSilicon's `0x534d`.
- Video uses a bulk endpoint (EP 3 IN, 1024 B SuperSpeed packets).
- The formats are YUYV (index 1, preferred) and MJPG (index 2). Both offer every size from
  the table above at **60, 50, 30, 20 and 10 fps**.
- 1080p60 YUYV needs about 249 MB/s, which fits within a 5 Gbit/s link.
- Controls: brightness, contrast, saturation and hue, each 0..100 (default 50).
- Audio: 2 channels, 48 kHz, S16_LE, synchronous endpoint (192 B per 1 ms packet).
- On a USB2 port this card would face the same bandwidth limit as the MS2109. It was only
  tested on a USB3 port.

## HID cable: CH340 + CH9329

The cable contains two chips connected back to back over TTL serial:

```
host PC ──USB── CH340 (USB-serial) ──UART── CH9329 (UART-to-HID) ──USB── target PC
```

During testing, both ends were plugged into the same machine (loopback).

### CH340 end (`1a86:7523`)

- Product string `USB Serial`, no serial number. Bound to the `ch341` driver as
  `/dev/ttyUSB0`, with stable path `/dev/serial/by-id/usb-1a86_USB_Serial-if00-port0`.
- Because there is no serial number, two identical cables would get the same `by-id` name.
  Only `/dev/serial/by-path` tells them apart.
- The device node is `root:dialout 0660`.

### CH9329 end (`1a86:e129` / `1a86:e329`)

- Strings: manufacturer `WWW.WCH.CN`, product `WCH UART TO KB-MS_V1.8`, serial
  `2019794E05E3`, bcdDevice 38.00, 100 mA.
- **The product ID depends on the work mode.** The stored PID is `0xE129`. The chip
  enumerates as `1a86:e129` in work mode 0 and as `1a86:e329` in work mode 2.
- HID interfaces in **work mode 2** (the configuration this project uses):

| If | Type | Report |
|---|---|---|
| 0 | Boot keyboard | 8 bytes: modifiers, reserved, 6 keys (usages 0–255). Output: 3 LEDs (Num, Caps, Scroll) |
| 1 | Media keys | Report 1 is System Control (power, sleep, wake; 3 bits). Report 2 is Consumer Control: a 3-byte bitmap of 24 keys (volume, mute, play/pause, next/previous, stop, eject, browser, mail, calculator, …) |
| 2 | Relative mouse | 3 buttons, X/Y/wheel as int8 |
| 3 | Absolute mouse | Report ID 2, 5 buttons, X/Y logical 0..4095 (16-bit fields), wheel int8 |

- In **work mode 0** (factory default), interfaces 0 and 1 are the same. Interface 2 holds
  both mice: report 1 is relative with 5 buttons, report 2 is absolute. Interface 3 is the
  custom HID device: vendor usage page `0xFFA0`, with 64-byte input, output and feature
  reports.
- In loopback in work mode 2, Linux gives the absolute-mouse interface a joystick node
  (`…-if03-mouse -> js0`) next to its event device. It behaves as a pointer.

#### Talking to the chip

[Communication protocol](https://github.com/AaLl86/MiniKvm_public/blob/main/Specs/CH9329%20Chip%20Serial%20communication%20protocol%20(English).pdf)

All of this was read and written with [`tools/ch9329-config.py`](../tools/ch9329-config.py).

Every frame, in both directions, is `57 AB <addr> <cmd> <len> <data…> <sum>`, where `sum` is
the low byte of the sum of all preceding bytes. The chip answers every command: with
`cmd | 0x80` on success, or `cmd | 0xC0` plus an error code.

`CMD_GET_INFO` (0x01) returns `38 01 01 00 00 00 00 00`:

- Firmware version `0x38`, which is V1.8.
- USB enumerated: `0x01`, yes.
- LED state `0x01`: Num Lock on.

`CMD_GET_PARA_CFG` (0x08) returns 50 bytes. These are the factory defaults, followed by this
project's configuration as written by `configure`:

```
factory: 82 80 00 00 00 25 80 08 00 00 03 86 1a 29 e1 00 00 00 01 00 0d 00 … 00
project: 02 80 00 00 01 c2 00 08 00 00 03 86 1a 29 e1 00 00 00 01 00 0d 00 … 00
```

| Byte(s) | Meaning |
|---|---|
| 0 | Work mode. With bit 7 set (`0x8x`), the MODE pins choose the mode, which is mode 0 when they are unconnected, and the low bits are ignored. `0x00`–`0x03` selects the mode in software |
| 1 | Serial mode, with the same bit-7 rule and the CFG pins |
| 2 | Serial address |
| 3–6 | Baud rate, big-endian (`0x2580` = 9600, `0x1C200` = 115200) |
| 7–10 | `08 00 00 03` at factory defaults. Bytes 9–10 are probably the serial packet timeout in ms (3) |
| 11–12 | VID, little-endian (`0x1A86`) |
| 13–14 | PID, little-endian (`0xE129`) |
| 15–19 | ASCII-mode timing and auto-Enter settings |
| 20 | ASCII-mode Enter character (`0x0D`) |

The rule for bit 7 is inferred from behaviour, not from documentation. A block with byte 1 =
`0x81` still answered protocol commands, so the stored "ASCII" value was being ignored.

Behaviour worth knowing:

- `CMD_SET_PARA_CFG` (0x09) only stores the block. `CMD_RESET` (0x0F) applies it, after
  which the target sees the device re-enumerate.
- `CMD_SET_DEFAULT_CFG` (0x0C) applies the default baud rate at once. Its reply arrives
  garbled at the old rate, and the chip then talks at 9600. The default USB functions only
  take effect after a reset.
- `CMD_GET_USB_STRING` (0x0A) returned all `0xFF` before the first factory reset. Afterwards
  it returned the built-in strings.

The cable shipped in work mode 0 at 9600 baud and now runs in work mode 2 at 115200.

#### Input reports

Measured on 2026-10-27 in loopback with `src/ch9329.c` and `evtest --grab`, in work mode 2:

- The chip replies to every keyboard and mouse frame with status `00`. Sending one frame,
  then waiting for its reply, gives a round trip of **4–8 ms at 115200** and about **23 ms at
  9600**. Consecutive key events reach the target about 4 ms apart at 115200.
- Absolute X/Y cover 0..4095 on the target's `ABS_X`/`ABS_Y`. The chip does no range
  checking: it copies the 16-bit value from the frame into the USB report as is. The
  descriptor declares each axis as a 13-bit field with logical range 0..4095, followed by 3
  padding bits, so the target reads only the low 13 bits. Linux then clamps out-of-range
  values:

  | Sent | Bytes in report | Target reads (13 bits) | Linux `ABS_X` |
  |---|---|---|---|
  | 4095 | `ff 0f` | 4095 | 4095 |
  | 4096 | `00 10` | 4096 | 4095 (clamped) |
  | 8191 | `ff 1f` | 8191 | 4095 (clamped) |
  | 8192 | `00 20` | 0 | 0 |
  | 65535 | `ff ff` | 8191 | 4095 (clamped) |

  Hosts that don't clamp can misbehave from 4096, and from 8192 the value wraps on every
  host, so the sender must clamp to 4095.
- Wheel: positive values scroll up (`REL_WHEEL` > 0), on both the absolute and the relative
  mouse.
- Relative moves arrive as sent, in steps of at most ±127.
- `CMD_MEDIA` (0x03) with `02` + 3 bytes sets the consumer key bitmap, in the bit order of
  the media interface's report descriptor (interface 1, report 2):
  `E9 EA E2 CD B5 B6 B7 B8 | 18A 221 22A 223 224 225 226 227 | 183 196 192 19E 194 206 B2 B4`
  (volume up, volume down, mute, play/pause, next, previous, stop, eject | mail, search,
  bookmarks, home, back, forward, stop, refresh | media player, browser, calculator, lock,
  file browser, minimize, record, rewind). `01` + 1 byte is report 1: bit 0 power, bit 1
  sleep, bit 2 wake. Only volume up was tried.
- With 7 keys held, the keyboard report carries ErrorRollOver (`01` × 6). Linux ignores
  that report, so the 7th key appears once another key is released.

#### Datasheet facts that matter (CH9329DS1 V1.1)

[Datasheet](https://www.wch-ic.com/download/file?id=277)

| Work mode | MODE1/MODE0 pins | USB function |
|---|---|---|
| 0 (default) | 1/1 | Keyboard (normal + media) + mouse (relative + absolute) + custom HID |
| 1 | 1/0 | Keyboard, normal keys only |
| 2 | 0/1 | Keyboard (normal + media) + mouse (relative + absolute). The datasheet recommends this mode for Linux, Android and macOS |
| 3 | 0/0 | Custom HID only (transparent data) |

| Serial mode | CFG1/CFG0 pins | Behaviour |
|---|---|---|
| 0 (default) | 1/1 | Protocol mode, framed commands. The viewer needs this mode |
| 1 | 1/0 | ASCII text typed as keystrokes |
| 2 | 0/1 | Transparent: raw bytes to the custom HID or keyboard reports |

- Settings are stored in flash and take effect after the next power-on or `CMD_RESET` (0x0F).
- Supported baud rates: 1200 to 115200, default 9600. **115200 is not supported when the
  chip runs from 3.3 V.**
- Pulling SET low forces protocol mode. Holding DEF low for more than 3 s restores factory
  settings.
