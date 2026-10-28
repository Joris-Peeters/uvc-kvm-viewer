# Architecture

How the code is organised, and the rules that keep it that way. What the app does is in
[design.md](design.md). This document is a target: most modules below do not exist yet. Add
them in the place given here.

## Layers

```
            main  ─────►  app  ◄──── actions
                           │
        ┌──────────────────┼──────────────────┐
        ▼                  ▼                  ▼
      ui/  (views)      input/             config, ini
        │                  │
        ▼                  ▼
      ui.c (microui ↔ SDL)  dev/  (capture, ch9329, audio, devscan)
```

Rules:

- **Device code (`dev/`) knows nothing about the UI.** It never includes microui or draws.
  It reports state through plain structs and getters, such as `ch9329_get_status()`.
- **Views (`ui/`) never touch devices.** They read app state and emit actions. No ioctls, no
  serial writes, no file I/O in a view.
- **Every user command is an action.** Shortcuts, toolbar buttons, menu entries and the
  shortcut list all go through the table in `actions.c`. A command that exists in two places
  is a bug.
- **Pure logic stays separate from I/O.** Protocol encoding, INI parsing, keymaps, mouse
  mapping and format selection are plain functions without side effects, so they can be unit
  tested without hardware. `ch9329_proto.c` (encoding) next to `ch9329.c` (I/O thread) is the
  pattern to follow.
- **Input never waits on video.** No lock or queue is shared between the input path and the
  video path.

## Module map

| Path | Purpose |
|---|---|
| `src/main.c` | Starts SDL, creates the window, runs the main loop |
| `src/app.c/.h` | The app state machine. Owns the devices, the settings and the session state, and carries out actions |
| `src/actions.c/.h` | The action table: id, label, shortcut, availability. Shortcut handling and the shortcut list read it |
| `src/config.c/.h` | Settings and known setups: defaults, load, save, XDG paths |
| `src/ini.c/.h` | Small INI reader and writer that keeps unknown keys |
| `src/dev/devscan.c/.h` | Lists capture cards and serial ports from the `by-id` directories, reads their capabilities, pairs devices by USB hub through sysfs, watches for hotplug with inotify |
| `src/dev/capture.c/.h` | V4L2 capture thread: format setup, mmap buffers, newest-frame slot |
| `src/dev/format.c/.h` | Chooses size, rate and raw or MJPEG from a card's capabilities. Pure |
| `src/dev/decode.c/.h` | MJPEG decoding with libjpeg-turbo, and raw format conversion |
| `src/dev/audio.c/.h` | Audio passthrough: finds the capture card's recording device, streams it to the default output |
| `src/dev/ch9329.c/.h` | CH9329 I/O thread: input queue, replies, link state, baud probing. Exists |
| `src/dev/ch9329_proto.c/.h` | CH9329 frame encoding and parsing. Pure. Exists |
| `src/dev/serial.c/.h` | Raw serial port setup. Exists |
| `src/input/input.c/.h` | SDL keyboard and mouse events → host key handling, HID usages, absolute or relative mouse inside the video rect |
| `src/input/keymap.c/.h` | Character → key and modifiers, one table per target layout. Pure |
| `src/input/paste.c/.h` | The paste job: feeds keys to the CH9329 at its pace, reports progress, cancels |
| `src/ui/ui.c/.h` | microui ↔ SDL3 glue: input, drawing, text with SDL3_ttf. Exists (in `src/`) |
| `src/ui/connect.c` | Connect panel |
| `src/ui/settings.c` | Settings overlay |
| `src/ui/toolbar.c` | Toolbar |
| `src/ui/notify.c/.h` | Notification queue and toasts |
| `src/ui/extra_keys.c` | Extra keys overlay |
| `src/ui/info.c` | Info overlay |
| `src/ui/shortcuts.c` | Shortcut list overlay, generated from the action table |
| `tests/` | Unit tests for the pure modules, run by `meson test` |

Existing files move to their directory when the first new module of that layer is added, not
before. The views share one header, `src/ui/views.h`, with one draw function per view.

## Threads

| Thread | Does | Talks to the main thread through |
|---|---|---|
| Main | SDL events, input mapping, UI, texture upload, rendering | n/a |
| Capture | `VIDIOC_DQBUF`, MJPEG decode, writes the newest-frame slot | The slot (swap under a short lock) plus an SDL user event to wake the main loop |
| CH9329 I/O | Sends queued reports, waits for replies, coalesces mouse movement, probes the baud rate | Its queue (input in) and `ch9329_get_status()` (state out) |
| Audio | SDL's own audio threads | SDL audio streams |

The main loop sleeps in `SDL_WaitEvent` and wakes on input, on a new frame (user event) or on
a timer when an animation is running. It does not render continuously.

**Newest-frame slot.** Three buffers: one being written by the capture thread, one ready, one
being uploaded by the main thread. The capture thread swaps the finished buffer with the
ready one. The main thread swaps the ready one with its own when it renders. A frame that is
not picked up in time is overwritten, so there is never a backlog.

## Data flow

**Input:** SDL event → `input` (host key check, then key usage or mouse mapping) →
`ch9329_key()` / `ch9329_mouse_*()` → CH9329 queue → I/O thread → serial port. None of these
steps waits for anything.

**Video:** V4L2 buffer → capture thread (decode if MJPEG) → newest-frame slot → main thread
uploads it to a streaming texture → renders it with the overlays on top.

**Actions:** a key or a click → `actions` looks up the action → `app` carries it out → views
show the new state in the next frame.

## App states

```
          ┌────────────── Disconnect ──────────────┐
          ▼                                        │
      CONNECT ── connect / auto-start ──►  SESSION
                                               │
                         ┌─────────────────────┴─────────────────────┐
                         │ capture:  streaming | no signal | lost     │
                         │ link:     ok | waiting/probing | lost      │
                         └───────────────────────────────────────────┘
```

Inside SESSION, the capture and link states change on their own: devices come and go, and
the target powers on and off. The session itself only ends through Disconnect or Quit.

## Testing

- Pure modules get unit tests in `tests/`, one executable per module, registered with
  `test()` in `meson.build`: `ch9329_proto`, `ini`, `config`, `keymap`, `input` (mouse
  mapping, host key), `format`.
- Device modules are tested by hand with the hardware. See "Testing with hardware" in
  `CLAUDE.md` and [hardware.md](hardware.md).

## Adding code

- Pick the layer first, then the module from the map. If nothing fits, add a row to the map
  in this document in the same change.
- A new user-facing command is a new action in `actions.c`, plus a row in the shortcut table
  in [design.md](design.md) if it has a shortcut.
- A new setting is a field in `config.h` with its default, plus a row in the settings table
  in [design.md](design.md).
