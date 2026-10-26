# Tools

Helper scripts for checking and setting up KVM hardware.

## list-capture-cards.sh

Lists available video devices and their capabilities. Requires `v4l-utils`.

```sh
tools/list-capture-cards.sh                  # all video devices
tools/list-capture-cards.sh /dev/video2      # only these devices (by-id paths work too)
```

For each device it prints:

- the USB ID and the negotiated link speed: 480 Mbit/s is USB 2.0, 5000 Mbit/s is USB 3.0
- the stable `/dev/v4l/by-id` path
- the ALSA card of the HDMI audio input
- every format, with the frame rates for each size

```
/dev/video2  USB Video: USB Video
  usb:    534d:2109, 480 Mbit/s
  path:   /dev/v4l/by-id/usb-MACROSILICON_USB_Video-video-index0
  audio:  hw:CARD=MS2109
  format: 'MJPG' (Motion-JPEG, compressed)
    1920x1080  60 30 25 20 10 fps
    ...
  format: 'YUYV' (YUYV 4:2:2)
    1920x1080  5 fps
    ...
```

Each UVC device also creates a metadata-only `/dev/video` node, and the script skips those.
Webcams are listed too, because V4L2 cannot tell them apart from capture cards. For image
controls such as brightness and contrast, use `v4l2-ctl -d <device> -l`.

## ch9329-config.py

Shows and changes the configuration of a CH9329 serial-to-HID chip over its serial protocol.
Requires Python 3, with no extra modules.

An alternative web-based tool also exists: [ch9329-web by ayufan](https://ch9329.ayufan.dev/)

```sh
tools/ch9329-config.py                       # same as `show`
tools/ch9329-config.py show --raw            # also dump the 50-byte parameter block
tools/ch9329-config.py configure --dry-run   # preview this project's settings
tools/ch9329-config.py configure             # work mode 2 at 115200 baud
tools/ch9329-config.py set --baud 57600      # change only the given settings
tools/ch9329-config.py factory-reset         # work mode 0 at 9600 baud
```

| Command | What it does |
|---|---|
| `show` | Prints firmware version, target USB status, lock LEDs, work and serial mode, address, baud rate, USB VID/PID and USB strings |
| `configure` | Sets the settings I recommend: work mode 2 (keyboard + mouse) at 115200 baud. Keeps everything else |
| `set` | Changes only the settings you pass: `--work-mode`, `--baud`, `--serial-mode`, `--address`, `--vid`, `--pid` |
| `factory-reset` | Restores the factory defaults |

`configure` and `set` both:

- list the changes first. With `-n` / `--dry-run`, they stop there.
- write nothing if the chip already has these settings.
- after writing, reset the chip to apply the settings, then read them back to check them.

Connecting:

- The serial port is the only entry in `/dev/serial/by-id`, unless you pass `--port`.
- The tool tries every baud rate until the chip answers. Pass `--current-baud` to skip the
  search, and `--current-address` if the chip's address is not 0.
- Both ends of the cable must be plugged in: the CH9329 is powered by the target's USB port.

Safety:

- `set` refuses to take the chip out of serial mode 0 (protocol mode) unless you add
  `--force`. In the other serial modes the chip no longer accepts configuration commands
  until its SET pin is pulled low.
- 115200 baud does not work when the chip runs from 3.3 V. On such a module, use
  `set --work-mode 2 --baud 57600` instead of `configure`.
- If the chip no longer answers at all, hold its DEF pin low for more than 3 seconds to
  restore the factory defaults.

See [diy.md](diy.md#configuration) for why these settings. hardware.md lists
[all modes](hardware.md#datasheet-facts-that-matter-ch9329ds1-v11) and the
[parameter block layout](hardware.md#talking-to-the-chip).
