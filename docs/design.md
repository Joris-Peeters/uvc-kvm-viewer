# Design

This document says how uvc-kvm-viewer behaves: what the user sees, what each shortcut does and
which settings exist. It is the spec for the app. The code layout is in
[architecture.md](architecture.md).

## Overview

The app has one window and two states:

1. **Connect.** A centred panel to pick the capture card and serial port.
2. **Session.** The target's video fills the window, and keyboard and mouse go to the target.

Everything else is an **overlay** drawn inside the same window: settings, extra keys, info,
shortcuts list, toolbar and notifications. There are no other windows. A second window on a
tiling Wayland compositor would be placed as a tile next to the video, and it cannot float over
a fullscreen window.

Who gets the keyboard and mouse:

- While an overlay that takes input is open (settings, extra keys, info, shortcuts), keys go to
  that overlay. Esc closes it.
- Otherwise they go to the target while it is [captured](#capture), except shortcuts with the
  host key (see [Keyboard shortcuts](#keyboard-shortcuts)).

Opening an overlay releases every key and mouse button on the target first, so nothing stays
held while the user is busy in the UI.

## Startup

The command line only takes `--help` and `--version`. Everything else lives in the config file.

- With **auto-start** on, the app connects at once to the most recently used
  [known setup](#known-setups) whose capture card and serial port are both present.
- Otherwise, or when no known setup is present, it shows the connect panel.

The **Disconnect** action (Host+D) always returns to the connect panel, so auto-start never
locks the user into one setup. Returning to the connect panel, by disconnecting or because a
device was unplugged, leaves fullscreen.

## Connect panel

### Capture card

- **Device.** A dropdown of the capture cards in `/dev/v4l/by-id/`. Only nodes that can capture
  video are listed. The metadata nodes that UVC cards also create are skipped.
- **Resolution** and **frame rate.** Two dropdowns with every size and rate the card offers,
  in any format.
  - Default: the largest size up to 1920x1080, at the highest rate up to 60 fps for that
    size. Higher resolutions are rarely useful for a KVM, and they cost bandwidth and
    latency.
  - If this card was used before, its last size and rate are pre-filled instead.
- **Format.** There is no control for it. The app uses raw video (such as YUYV) when the card
  delivers it at the chosen size and rate, and MJPEG otherwise. A note under the dropdowns says
  which one and why:
  - "Raw (YUYV), uncompressed."
  - "MJPEG (compressed). Raw only goes up to 5 fps at this size."

  USB 2.0 cards can only carry raw video at low resolutions or rates. See
  [hardware.md](hardware.md#usb2-card-macrosilicon-ms2109-534d2109).

### Serial port

- **Device.** A dropdown of the ports in `/dev/serial/by-id/`. The app pre-selects the port
  that sits behind the same USB hub as the chosen capture card. That is the case for all-in-one
  devices such as the Openterface Mini-KVM and KVM-GO and the Sipeed NanoKVM-USB. With a DIY
  cable, the user picks it.
- **Baud rate.** There is no control for it, and no way to fix it: it is always detected,
  and saved with the setup. Under the dropdown, the panel shows what it found: "CH9329 V1.8,
  115200 baud, target connected".

How the baud rate is found:

1. With a saved rate, the app sends GET_INFO at that rate only. While the chip answers, no
   other rate is ever tried.
2. Without a saved rate, or when the saved rate gets no reply, it tries 115200, 57600 and
   9600, then the remaining rates from 1200 to 38400. Each try is one GET_INFO with a short
   timeout.
3. The first rate that answers is saved with the setup.

The chip's rate only changes when someone changes it: `tools/ch9329-config.py`, a vendor app,
or a factory reset back to 9600. Step 2 handles that case without help from the user.

**A chip that does not answer is not an error.** On most cables the CH9329 is powered from the
target's USB port, so it stays silent while the target is off. The session starts anyway, with
video, and shows "Keyboard/mouse link: waiting for target". The probe keeps running in the
background, using the same steps as above, until the chip answers. The same loop runs when the
link is lost during a session.

Changing the rate stored *in the chip* is not the viewer's job. Use
[`tools/ch9329-config.py`](tools.md).

### Known setups

A setup is a capture card and serial port pair. Both are identified by their `by-id` path.

- Every successful connect saves the setup with its resolution, frame rate and detected baud
  rate. There is no Save button and no name to type.
- The label comes from the devices' USB product names, such as "USB Video + USB Serial".
  When both are the same product, as on all-in-one devices, the name is shown once.
- The connect panel lists the known setups, most recently used first.
  - Setups whose devices are both present have **Connect** and **Delete** buttons.
  - Setups with a missing device are greyed out and only have **Delete**.

This means two devices with different needs, such as a NanoKVM-USB at 720p and 57600 baud and
a KVM-GO at 1080p and 115200 baud, each connect with their own settings and no changes.

Devices without a USB serial number (many CH340 cables and MS2109 cards) get the same `by-id`
path when two identical ones are plugged in. The app does not try to tell them apart.

## Session

### Video

- The video is scaled to fit the window, with its aspect ratio kept and black bars where
  needed.
- The newest frame is always shown. A frame that arrives late is dropped, never queued.
- Video never holds up input. Keyboard and mouse events go to the CH9329 queue at once.

### Mouse

There are two modes. The default is set in the settings, and Host+M switches between them.

- **Absolute.** The pointer position inside the video maps to the target's 0..4095 range on
  each axis. Outside the video (on the black bars) nothing is sent. While captured, the host
  cursor can be hidden over the video (setting `hide_cursor`), because the target draws its
  own.
- **Relative.** While captured, the pointer is hidden and locked to the window, and movement
  is sent as relative motion.

Switching modes releases all keys and mouse buttons first. The [capture](#capture) state
stays: switching to relative while captured locks the pointer at once.

### Capture

Keyboard and mouse share one capture state:

| State | Keyboard and mouse | Desktop shortcuts (Super, Alt+Tab…) | Pointer in relative mode |
|---|---|---|---|
| **Released** | Stay with the host. Nothing goes to the target | Host | Free |
| **Captured** | Go to the target | Host | Locked to the window |
| **Exclusive** | Go to the target | Target | Locked to the window |

Host key combinations work in every state, and the host key itself is never sent. The target's
lock LEDs (Num, Caps and Scroll Lock) are read from the chip and shown in the toolbar, next to
the state.

**The active level** is Captured or Exclusive. The setting `exclusive_capture` chooses it for
each window mode: by default Exclusive in fullscreen and Captured in a window. **Host+G**
switches between the two, and captures, until the window next enters or leaves fullscreen, the
same way Host+T does for the toolbar.

In Exclusive, the app asks the compositor to pass desktop shortcuts to the window (keyboard
grab), and Alt+Tab is not kept back for the desktop. The host key is the way out. If the grab
fails, one notification says so, and desktop shortcuts stay with the host.

- A session starts captured at the active level.
- **The host key on its own** (pressed and released with no other key) releases.
- **A click on the video** captures again. That click is not sent to the target.
- **The window gaining focus** captures again, with `capture_on_focus` on. Off (the default),
  the state stays as it was.
- **Focus.** Without focus the window gets no keys, so losing focus only releases what is held
  on the target. With the absolute mouse the state stays: moving, clicking and scrolling over
  the video still go to the target, so a viewer on one monitor works while another window has
  focus. The relative mouse is released, as the pointer cannot stay locked.
- **Overlays** and the connect panel suspend capture: the app behaves as Released. Closing an
  overlay brings back the state from before it opened.

Every drop to a lower level, to Released or from Exclusive to Captured, releases all keys and
mouse buttons on the target. A key pressed during a [paste](#paste) cancels it in every state.

### Releasing keys

Every key, media key and mouse button is released on the target when:

- the window loses focus;
- an overlay opens;
- the [capture](#capture) state drops to a lower level, such as with the host key;
- the mouse mode changes;
- the session disconnects, or the app quits;
- the serial link comes back after being lost.

### Paste

Host+V types the clipboard's text on the target.

- The CH9329 sends key *positions*, not characters, so the app needs to know the target's
  keyboard layout (`target_layout`). It ships with US first. Each layout is a table from
  characters to key and modifiers.
- Characters the layout cannot type are skipped. The final notification counts them.
- Expect about 100 characters per second at 115200 baud and about 20 at 9600. Each character
  is a press and a release, and the chip answers each one before the next is sent.
- A notification shows progress: "Pasting 120/4000. Press any key to cancel."
- **Any key press cancels the paste.** That key is not sent to the target. A host shortcut also
  cancels it. Keys still held by the paste are released.

### Losing a device

- **Capture card or serial adapter unplugged:** the session ends and the connect panel opens,
  saying which device was unplugged. Everything is released on the target first, if the
  adapter is still there. The app watches the `by-id` directories with inotify, so the
  panel's lists follow devices being plugged in and out.
- **No HDMI signal:** the last frame stays, dimmed, with a banner: "No signal".
- **The chip stops answering** (the target was turned off or unplugged): a banner says
  "Keyboard/mouse link lost". The session goes on and the app keeps probing, as described in
  [Serial port](#serial-port).

### USB-A switch

On Openterface devices with a CH32V208 (Mini-KVM v1.2, KVM-GO), Host+U switches the USB-A
port or SD card reader between host and target. The app reads the state back from the device,
because a physical switch or button can change it too. On other devices the action is hidden.
See [openterface-protocol-notes.md](openterface-protocol-notes.md).

## Keyboard shortcuts

**Host** is the host key, right Ctrl by default (setting `host_key`). Laptops without a right
Ctrl can pick another key.

| Shortcut | Action |
|---|---|
| Host+F | Toggle fullscreen |
| Host+V | Paste the clipboard as keystrokes |
| Host+M | Switch between absolute and relative mouse |
| Host+G | Switch between captured and exclusive capture |
| Host+Del | Send Ctrl+Alt+Del |
| Host+K | Extra keys |
| Host+U | USB-A switch (CH32V208 devices only) |
| Host+T | Toggle the toolbar |
| Host+, | Settings |
| Host+I | Info |
| Host+/ | List all shortcuts |
| Host+D | Disconnect, back to the connect panel |
| Host+Q | Quit |
| Host (alone) | Release capture |
| Esc | Close the open overlay |
| Any key during paste | Cancel the paste |

The shortcut list (Host+/), the toolbar tooltips and this table all come from one action table
in the code, so they cannot disagree.

Shortcut letters follow the host's keyboard layout: on AZERTY, Host+Q is the key labelled Q.
Keys sent to the target are positions, so the target's own layout decides what they type.

## UI elements

### Toolbar

A thin bar at the top of the window. The `toolbar` setting turns it on in a window, in a window
and in fullscreen, or never.

- In a window it is always shown, above the video. The video is scaled into the space below it.
- In fullscreen it slides down over the video when the pointer touches the top edge, and slides
  away when the pointer leaves it.

Host+T turns it off or on until the window next enters or leaves fullscreen.

- Buttons: mouse mode, paste, Ctrl+Alt+Del, extra keys, info, USB-A switch (when supported),
  fullscreen, settings, disconnect.
- Status: the [capture](#capture) state (Released, Captured or Exclusive; its tooltip says
  what it means and which keys change it), the target's Num, Caps and Scroll Lock LEDs, the
  keyboard/mouse link state, and the capture size and frame rate.

With the relative mouse captured, the pointer is locked to the window, so the toolbar can only
be reached after releasing it with the host key.

### Notifications

Short messages in a corner that disappear after a few seconds. Examples:

- mouse mode switched, captured or exclusive capture chosen with Host+G;
- USB-A port switched;
- paste progress, finished or cancelled.

With `notifications` off, these informational messages are hidden. Errors always show: a lost
link, a lost capture card, or a font or audio device that could not be opened.

### Extra keys

An overlay with keys that a host keyboard cannot send or does not have:

- **System:** Power, Sleep, Wake. Power asks for confirmation.
- **Media:** the 24 consumer keys the chip supports: volume, mute, play/pause, next, previous,
  stop, eject, mail, search, browser keys, calculator, lock and others. See `ch9329_consumer`
  in `src/ch9329_proto.h`.
- **Missing keys:** Insert, Print Screen, Pause, Scroll Lock, Menu, F13–F24.
- **Combinations:** Ctrl+Alt+Del, Ctrl+Alt+F1 to F12.

### Settings

An overlay with the settings below, in the same groups. Changes apply at once and are saved to
the config file.

### Shortcuts

Host+/ shows the [shortcut table](#keyboard-shortcuts) with the configured host key filled in.
The connect panel points to it.

### Info

A read-only overlay with live values, and a **Copy** button that puts the text on the clipboard
for bug reports.

- **App:** version, SDL and SDL3_ttf versions, video driver (wayland or x11), renderer.
- **Capture card:** name, `by-id` path, USB ID and link speed; format, size, requested and
  measured frame rate; dropped frames.
- **Keyboard/mouse link:** serial `by-id` path; chip (WCH CH9329 or Openterface CH32V208) and
  firmware version; baud rate; link state; whether the
  target has enumerated the HID device; lock LEDs; round-trip time, errors and timeouts.
- **Audio:** on or off, the recording device that was matched, the playback device.

## Settings

| Group | Key | Values | Default | Meaning |
|---|---|---|---|---|
| General | `auto_start` | `true`, `false` | `false` | Skip the connect panel when a known setup is present |
| General | `start_fullscreen` | `true`, `false` | `false` | Go fullscreen when a session starts |
| General | `toolbar` | `never`, `windowed`, `always` | `always` | Where the toolbar shows: above the video in a window, sliding in at the top edge in fullscreen |
| General | `notifications` | `true`, `false` | `true` | Show informational notifications. Errors always show |
| Input | `host_key` | `rctrl`, `ralt`, `rgui`, `menu` | `rctrl` | The key for shortcuts. Never sent to the target |
| Input | `mouse_mode` | `absolute`, `relative` | `absolute` | Mouse mode at the start of a session |
| Input | `target_layout` | `us`, … | `us` | The target's keyboard layout, used by paste |
| Capture | `exclusive_capture` | `never`, `fullscreen`, `always` | `fullscreen` | When capture is Exclusive: Super, Alt+Tab and similar go to the target too |
| Capture | `capture_on_focus` | `true`, `false` | `false` | The window gaining focus captures, even after a release with the host key |
| Capture | `hide_cursor` | `true`, `false` | `false` | Hide the host cursor over the video while captured with the absolute mouse |
| Audio | `audio` | `true`, `false` | `true` | Play the capture card's audio |

**Audio.** There is no device choice. The input is the audio interface of the capture card
itself: the app finds the sound card under the same USB device in sysfs, and matches it to
SDL's recording devices by its ALSA name. The output is the system's default playback device.
If no match is found, one notification says so and the session runs without audio.

## Files

The app follows the XDG base directory spec.

| File | Contents |
|---|---|
| `$XDG_CONFIG_HOME/uvc-kvm-viewer/config.ini` (default `~/.config/…`) | Settings and known setups |
| `$XDG_STATE_HOME/uvc-kvm-viewer/state.ini` (default `~/.local/state/…`) | Window size and position |

`config.ini` is written by the app, but it stays readable and can be edited by hand while the
app is closed. Unknown keys and sections are kept. Comments are not: the app rewrites the file
without them.

Each known setup is a section of its own, `[setup.1]`, `[setup.2]` and so on. The app renumbers
them on every save, most recently used first, so the numbers carry no meaning.

```ini
[settings]
auto_start = true
start_fullscreen = false
toolbar = always
notifications = true
host_key = rctrl
mouse_mode = absolute
target_layout = us
exclusive_capture = fullscreen
capture_on_focus = false
hide_cursor = false
audio = true

[setup.1]
video = /dev/v4l/by-id/usb-MACROSILICON_USB_Video-video-index0
serial = /dev/serial/by-id/usb-1a86_USB_Serial-if00-port0
width = 1920
height = 1080
fps = 60
detected_baud = 115200
last_used = 2026-10-28T21:14:03Z

[setup.2]
video = /dev/v4l/by-id/usb-Example_KVM-video-index0
serial = /dev/serial/by-id/usb-Example_KVM-if00
width = 1280
height = 720
fps = 60
detected_baud = 57600
last_used = 2026-10-20T08:02:41Z
```

`detected_baud` is what the last probe found, and is tried first next time. The paths of the second setup are made up for the example.
