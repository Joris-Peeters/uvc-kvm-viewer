# Openterface hardware protocol notes

Read-only analysis for a C11/SDL3 KVM viewer. Nothing was built, run, or connected to hardware.

**Sources (commit, licence)**

| Tag | Repository | Commit | Licence |
|---|---|---|---|
| (none) | `TechxArtisanStudio/Openterface_QT` (host app) | `9cac2ca` (2026-10-21) | GPL-3.0 |
| `KM:` | `TechxArtisanStudio/Openterface_KM` (CH32V208 firmware, "KVMGo and MiniKVM v2") | `321d4e4` (2026-09-24) | AGPL-3.0 |
| `CORE:` | `TechxArtisanStudio/Openterface_Core` (vendor C SDK) | `4f14fba` (2026-10-08) | **no licence file** (all rights reserved by default: read it, don't copy it) |

Paths without a prefix are in Openterface_QT. **[V]** = verified from code. **[I]** = inferred. **[?]** = cannot be determined from source.
Caveat: `KM:` is the *current* firmware source. Units in the field may run older firmware [?].

---

## 0. Hardware generations at a glance

| App's internal name | Capture chip (VID:PID) | Vendor-HID hidraw | Serial (VID:PID, node) | Serial MCU | Baud | Product label used by the app |
|---|---|---|---|---|---|---|
| Gen1 | MS2109 `534D:2109` | same device | `1A86:7523` → `/dev/ttyUSB*` (CH340) | CH9329 behind CH340 | 9600 or 115200 | "Mini-KVM" |
| Gen2 | MS2130S `345F:2132` (USB 3) | same device | `1A86:FE0C` → `/dev/ttyACM*` (native CDC-ACM) | CH32V208 | 115200 fixed | "KVMGO" |
| Gen3 | MS2109S `345F:2109` | same device | `1A86:FE0C` → `/dev/ttyACM*` | CH32V208 | 115200 fixed | "KVMVGA" (app) / "KVM Go V3" (CORE) |
| recovery | MS2130S DFU `345F:0001` | yes | – | – | – | (firmware-update only) |
| CH32V208 ISP | `1A86:55E0` or `4348:55E0` | – | – | WCH bootloader | – | (firmware-update only) |

Evidence: `device/platform/DeviceConstants.h:13-28`, `device/platform/AbstractPlatformDeviceManager.cpp:4-19`, `video/detection/ChipDetector.cpp:46-49,78-81`, `serial/chipstrategy/ChipStrategyFactory.h:38-41`, `ui/coordinator/devicecoordinator.h:138-142`, `CORE:src/profile/profile.c:23-170`, `docs/ch32_firmware_flashing.md` ("Step 1").

How this compares with your assumptions:
- MS2109 + CH340 + CH9329 for early Mini-KVMs: **confirmed** [V]. The app matches CH340 `7523` only, never CH341 `5523` [V].
- CH32V208 on `1A86:FE0C` as `/dev/ttyACM*`: **confirmed** [V]. KM's host-side descriptor is `1A86:FE0C` (`KM:APP/USBLIB/CONFIG/usb_desc.c:34-35`).
- Which retail product uses which capture chip is **not consistent across the vendor's own code**. The app calls `345F:2109` "KVMVGA"; CORE calls it "KVM Go V3". The KM firmware builds for board 1 = KVM-GO, 2 = "mini kvm (version 1.2)", 3 = KeyMod (`KM:APP/include/Version_selection.h`). Do not key behaviour on product names. Key it on **serial VID:PID (CH9329 vs CH32V208)** plus **capture VID:PID**, as the app does (`ui/mainwindow.cpp:698-732`).
- Once the serial port is open, a CH32V208 unit tells you its board type: GET_INFO byte 0 = 1/2/3 (see §2.2). [V firmware]

---

## 1. Device discovery and pairing (Linux)

### 1.1 What is matched
All matching is on the **USB device's** `idVendor`/`idProduct` sysattrs. For each tty/hidraw/video4linux/sound node, the app walks parents until it reaches a node with subsystem `usb`, devtype `usb_device` (`device/platform/LinuxDeviceManager.cpp:327-358`).

- **No interface numbers are checked.** Any `hidraw` under a matching USB device is accepted (`LinuxDeviceManager.cpp:802-849, 1110-1163`).
- Fallback when no path is bound: scan `/sys/class/hidraw/*/device/uevent` for `HID_NAME` containing `Openterface` or `MACROSILICON` (`video/transport/LinuxHIDTransport.cpp:133-160`).
- **Video:** any `video4linux` node on the same unit. A node whose name contains `video0` wins; otherwise the last one seen wins (`LinuxDeviceManager.cpp:851-881, 1166-1190`). This is fragile; pick the V4L2 node that has `V4L2_CAP_VIDEO_CAPTURE` instead.
- **Audio:** any `sound` node whose devnode contains `pcm` or `control`; the last one wins (`:883-907, 1193-1214`).
- **USB serial numbers (`iSerial`) are never used** for pairing (no references under `device/`) [V by absence].

### 1.2 Pairing a capture device with its serial port
**Gen1 (MS2109 + CH340)** (`LinuxDeviceManager.cpp:506-536, 671-928`):
- Both chips sit behind an internal hub. The key is the **hub port chain**: the device's port chain with its last `.N` removed. For example, `1-2.1` (MS2109) and `1-2.2` (CH340) both map to `1-2` (`:479-503`).
- tty, hidraw, video and sound nodes are all attached by hub port.

**Gen2/Gen3 (345F:* + CH32V208)** (`:538-669, 966-1103`). Matching uses the companion device's port chain:
1. **Exact rule:** the serial's hub port equals the companion's hub port with its last number +1 (`1-3` → `1-4`) (`:1281-1329`).
2. **Fallback:** same hub.
3. **Weakest rule:** "related" port chains. That means the same hub, a sub-device, within ±2 port numbers, **or simply on different buses** (`:1338-1409`). The different-bus case exists because on USB 3 the MS2130S enumerates on the SuperSpeed root hub while the CH32V208 sits on the USB 2 root hub (`device/DeviceLifecycleManager.cpp:1112-1129`, `docs/USB3_Companion_PortChain_Implementation.md`).
4. **Several units attached and the rules conflict:** pairs are repaired by enumeration order. The key is `busnum*1000+devnum`, and the serial enumerated *after* the companion is preferred (`:966-1054`).
- HID, video and audio for Gen2/3 must sit on exactly the companion's port chain, with no hub stripping (`:1105-1214`).

[I] **Better approach for your app:** for USB 3 units, follow the root-port peer link in sysfs (`.../usbX-portN/peer`). It joins the SuperSpeed and High-Speed halves of the same physical port. Fall back to the app's +1/enumeration-order heuristics only when that fails. Verify on real hardware (`udevadm info -a`, `ls -l /sys/bus/usb/devices/*/port/peer`).

### 1.3 Permissions (`packaging/archlinux/openterfaceqt-udev.rules:1-16`)
- `TAG+="uaccess"` is set for: usb + hidraw on `534d:2109`, usb + tty on `1a86:7523`, usb + tty on `1a86:fe0c`, and usb on `1a86:55e0` / `4348:55e0` (ISP).
- **No hidraw rule exists for `345f:2132`, `345f:2109` or `345f:0001`.** That is a gap you must fill yourself.
- `brltty` can claim the CH340 (`docs/archlinux_installation.md:150-155`).

---

## 2. Keyboard / mouse path

### 2.1 Framing (identical on CH9329 and CH32V208)
`57 AB <addr=00> <cmd> <len> <payload…> <sum>`, where sum = byte sum of everything before it, mod 256 (`serial/protocol/SerialProtocol.cpp:48-55`; `KM:APP/usbd_compostie_km.c:441-477`).
- Successful replies use `cmd|0x80`.
- **CH32V208 error replies use `cmd|0xC0`** with a 1-byte status (`KM:APP/usbd_compostie_km.c:91-126`). The app only special-cases 0xC0–0xCF (`SerialProtocol.cpp:207-216`).
- Status codes: `00` ok, `E1` timeout, `E2` header, `E3` unknown cmd, `E4` checksum, `E5` param, `E6` frame/exec. KM adds `E9`/`EA`/`EB` for flash erase/program/verify failures (`serial/ch9329.h:44-57`, `KM:APP/include/usbd_composite_km.h:22-31`).

### 2.2 Commands and payloads

| Cmd | Payload sent by the app | Reply | CH9329 | CH32V208 (KM) | Evidence |
|---|---|---|---|---|---|
| `01` GET_INFO | – | `81`, len 8: `[0]` version · `[1]` target USB enumerated (0/1) · `[2]` LEDs bit0 Num, bit1 Caps, bit2 Scroll · `[3..7]` reserved | `[0]` = chip version [I] | `[0]` = **board id 1 KVM-GO / 2 Mini-KVM v1.2 / 3 KeyMod**; `[3]`=`06` | `ch9329.h:89-128`, `SerialProtocol.cpp:257-279`, `KM:usbd_compostie_km.c:128-150` |
| `02` keyboard | 8 B: modifier, `00`, 6 keycodes | `82` status | yes | yes; **len must be exactly 8**, else `E5` | `ch9329.h:21`, `KM:…:232-244` |
| `03` media/ACPI | *not used by app* | `83` | per datasheet [I] | `[0]=01` + ACPI code (len 2) **or** `[0]=02` + 3-byte consumer bitmap (len 4) | `KM:APP/keyboard_handler.c:188-230` |
| `04` abs mouse | 7 B: `02`, buttons, X lo, X hi, Y lo, Y hi, wheel | `84` | 0..4095 [I datasheet] | X/Y **shifted left by 3** into a 0..32767 HID report; buttons masked to bits 0–2 | `target/MouseManager.cpp:44-80`, `KM:APP/mouse_handler.c:50-52,96-142`, `KM:APP/usbd_desc.c:792` |
| `05` rel mouse | 5 B: `01`, buttons, dx (int8), dy (int8), wheel (int8) | `85` | yes | yes | `MouseManager.cpp:88-123` |
| `08` GET_PARA_CFG | – | `88`, len `0x32` | real config | **canned** 50-byte block: mode `80`, cfg `80`, 115200, VID/PID `1A86:E129` | `KM:…:413-430` |
| `09` SET_PARA_CFG | see §2.4 | `89` | yes | **not implemented → `E3`** | `KM:…:432-437` |
| `0B` SET_USB_STRING | `[type][n][n ASCII bytes]`, frame len = n+2 | `8B` | yes | not implemented | `serial/SerialPortManager.cpp:3232-3285` |
| `0C` SET_DEFAULT_CFG | – | `8C` | factory defaults | not implemented | `serial/FactoryResetManager.cpp:90-163` |
| `0F` RESET | – | `8F` | chip reboot | **not implemented → `CF E3`**, but the app treats any reply as OK | `SerialPortManager.cpp:1097-1145`, `KM:…:432-437` |
| `17` USB/SD switch | `00 00 00 00 <op>` | `97`, len 1 | **no** | yes (see §4.1) | `ch9329.h:26-30`, `KM:APP/sd_switch.c:187-224` |

Firmware-only extensions on CH32V208, none used by the app (`KM:APP/include/usbd_composite_km.h:43-55`, `KM:APP/peripheral.c:198-260`):
- `18` DS18B20 temperature
- `19` BLE advertising parameters
- `22` BLE pairing/bonds
- `23` BLE name (**writes flash, then reboots**)
- `30` USB work mode (**writes flash, then reboots**, §4.4)
- `31` system reset

### 2.3 Mouse and keyboard details
- **Absolute coordinates:** `x_abs = round(x_in_video_widget * 4096 / widget_width)`, clamped to **0..4096** (not 4095) (`ui/inputhandler.cpp:156-165, 608-613`). Same for Y; sent little-endian.
  - On CH32V208, 4096<<3 = 32768, one past the descriptor's logical max of 32767 [V firmware]. **Clamp to 4095.**
- **Buttons:** Qt values are passed straight through (Left=1, Right=2, Middle=4 = HID bits).
- **Wheel:** `delta/50` as int8 (`MouseManager.cpp:125-133`).
- **Relative mouse:** dx/dy are truncated with `&0xFF` and **not clamped** to ±127. Clamp yourself.
- **Lock keys:** toggled by sending a normal key report with `53` (Num), `39` (Caps) or `47` (Scroll) (`SerialPortManager.cpp:39-41, 4793-4815`). The resulting state is read back from GET_INFO byte `[2]`.
- **GET_INFO polling:** every 3 s (`SerialPortManager.cpp:258`). A reply is accepted as valid when byte 0 is `57` and byte 3 is `81` (`:4635`).
- **Target-side USB descriptor** (what the target machine sees):
  - CH9329: `1A86:E129` (from the config the app writes, §2.4).
  - CH32V208: `1A86:FE00`, manufacturer "TechxArtisan", product "Openterface Target" (`KM:APP/include/usbd_desc.h:30-31`, `KM:APP/usbd_desc.c:985-1030`).
  - CH32V208 can alternatively be built as a digitizer/stylus (`EP3_USE_STYLUS`).

### 2.4 Baud rate handling and config writes
- **CH9329:** tries the stored baud first, then the other one (9600/115200), two cycles. Success = a GET_INFO reply, then a GET_PARA_CFG read whose VID/PID and string flag are cached (`SerialPortManager.cpp:1019-1041, 1084-1094, 1174-1240`; `serial/chipstrategy/CH9329Strategy.h:46-54`).
- **CH32V208:** 115200 only. On open: `0F` RESET (≤5 retries with back-off), then GET_INFO (≤5 retries) (`SerialPortManager.cpp:1097-1145`; `CH32V208Strategy.cpp:55-188`). CDC line coding is presumably ignored [I]. CORE lists 9600 for `FE0C` (`CORE:profile.c:51,75,99`) [?].
- **Config writes happen only on explicit user action**, never automatically on connect: Target-Control "Apply" (`SerialPortManager.cpp:4880-4936`) and baud changes (`:4163-4180`). The app sends `09` and then, 50 ms later, `0F` (`CH9329Strategy.cpp:94-180`).

`09` SET_PARA_CFG payload as the app builds it (50 bytes; offsets within the payload) (`ch9329.h:22-24,130-157`; `CH9329Strategy.cpp:69-92`):

| Off | Size | Value written | Meaning |
|---|---|---|---|
| 0 | 1 | UI mode 0–3, **default 2** | 0 = kb+mouse+custom HID, 1 = kb only, 2 = kb+mouse, 3 = custom HID (`ui/preferences/targetcontrolpage.cpp:51-65`) |
| 1 | 1 | `80` | serial comm mode (protocol) |
| 2 | 1 | `00` | address |
| 3 | 4 | `00 01 C2 00` / `00 00 25 80` | baud, big-endian |
| 7 | 2 | `08 00` | reserved |
| 9 | 2 | `00 03` | packet interval, ms |
| 11 | 2 | `86 1A` | target VID (LE) |
| 13 | 2 | `29 E1` | target PID (LE) |
| 15 | 2 | `00 00` | keyboard upload interval |
| 17 | 2 | `00 01` | keyboard release timeout |
| 19 | 1 | `00` | auto-enter |
| 20 | 8 | `0D 00 00 00 00 00 00 00` | enter-key codes |
| 28 | 8 | zeros | key filter start/end |
| 36 | 1 | `00` | custom USB-string enable flag (always 0 here [?]) |
| 37 | 13 | zeros | speed mode + reserved |

`0B` string type: 0 = manufacturer, 1 = product, 2 = serial (`SerialPortManager.cpp:3232-3236`). The UI's enable bits do not line up with these type indices (`targetcontrolpage.cpp:276-279`) [?].

### 2.5 Modem-control lines (important for your open() code)
- **DTR:** deasserted immediately after open "to prevent CH9329/CH340 from triggering USB bus reset" (`SerialPortManager.cpp:2123-2126`). A 500 ms DTR pulse is the Gen1 "restart switchable USB" (`:3039-3073`). Linux asserts DTR and RTS on `open()`, so clear DTR with `TIOCMBIC` straight after opening.
- **RTS:** asserting RTS for 4 s and then releasing it is the app's "factory reset" (`FactoryResetManager.cpp:46-70`). The app also uses it as recovery when CH32V208 reports the target disconnected for more than 2 s (`SerialPortManager.cpp:1494-1600`). KM firmware accepts and **ignores** `SET_CONTROL_LINE_STATE` (`KM:APP/USBLIB/CONFIG/usb_prop.c:903-907`), so on current CH32V208 firmware this does nothing [V]. On Gen1 the RTS wiring is unknown [?]. Don't toggle RTS.

---

## 3. Vendor HID interface on the capture chip

### 3.1 Transport
- Opened with `open(path, O_RDWR)`, where path is the hidraw node found in §1.
- Uses **feature reports only**: `ioctl(HIDIOCSFEATURE(len))` to send, `ioctl(HIDIOCGFEATURE(len))` to receive with the caller's report ID in byte 0 (`video/transport/LinuxHIDTransport.cpp:72-112`). No interrupt `read()`/`write()`.
- A send+get pair must be atomic. The app holds a mutex across both (`video/videohid.cpp:481-512`).
- Status polling runs every 1 s (`video/videohid.h:209-219`).

### 3.2 Request / response layout ("XDATA" register access)
Request (SET_FEATURE):

| Byte | 0 | 1 | 2 | 3 | 4..7 | rest |
|---|---|---|---|---|---|---|
| | report ID | opcode | addr hi | addr lo | data (write only; the app writes 1 meaningful byte + 3 zeros) | 0 |

Response (GET_FEATURE, same length, byte 0 preset to the same report ID): **the value is at byte 4** [V]. Bytes 1–3 are presumably an echo of opcode and address [I]. Bytes 5–7 are unused by the app [?].

Report ID and length per chip, tried in order (`video/videohidchip.cpp`):

| Chip | Read | Write | Evidence |
|---|---|---|---|
| MS2109 | 9 B, ID 0. If SET fails, retry with ID 1 (that path reads the value from byte 3) | 9 B, ID 0 | `:23-69` |
| MS2109S | 11 B ID 0 → 11 B ID 1 → 65 B ID 0 | 9 B, ID 0 | `:75-189` |
| MS2130S | 11 B ID 1 → 11 B ID 0 → 11 B ID 1 → 65 B ID 0 | 11 B ID 1 → 65 B ID 0 | `:195-354` |

The fallbacks show the vendor wasn't sure either. Read the report descriptor (`HIDIOCGRDESC`, or `hid-decode /sys/class/hidraw/hidrawN/device/report_descriptor`) and use the declared feature-report ID and size.

### 3.3 Opcodes

| Opcode | Use | Risk |
|---|---|---|
| `B5` | XDATA read (16-bit addr) | safe |
| `B6` | XDATA write | **writes chip RAM/registers** |
| `E5` | EEPROM read, 1 byte per transaction, value at byte 4 (MS2109) | safe, slow |
| `E6` | EEPROM write, 1 byte per transaction (MS2109) | **flash: can brick** |
| `C5` / `C6` | 8-bit SFR read/write (MS2130S flash prep) | **dangerous** |
| `F4`, `FB`, `FD`, `E7`, `F8`, `FC` | MS2130S SPI flash: size + enter-program-mode, sector erase, erase status, burst read/write, V1 write, mode probe | **never send** |

Sources: `video/ms2109.h:44-48`, `video/videohid_eeprom.cpp:13-31,138-170`, `videohidchip.cpp:361-787`.

### 3.4 Register map (all single-byte reads via `B5`)

| Item | MS2109 | MS2109S | MS2130S | Decode |
|---|---|---|---|---|
| HDMI signal present | `FA8C` | `FD9C` | `FA8D` | bit0 |
| Input width H/L | `C6AF`/`C6B0` | `C703`/`C704` | `1CFC`/`1CFD` | (H<<8)\|L |
| Input height H/L | `C6B1`/`C6B2` | `C705`/`C706` | `1CFE`/`1CFF` | (H<<8)\|L |
| Input fps H/L | `C6B5`/`C6B6` | `C617`/`C618` | `1D02`/`1D03` | raw/100 |
| Pixel clock H/L | `C73C`/`C73D` | `C8C5`/`C8C6` | `1D00`/`1D01` | raw/100 = MHz |
| Firmware version (4 bytes) | `CBDC`..`CBDF` | `CBDC`..`CBDF` | `1FDC`..`1FDF` | each byte printed as 2-digit decimal, e.g. `24081309` |
| Physical USB switch (GPIO0) | `DF00` bit0 (1 = target) | n/a (app uses addr `0000`!) | `DF00` "assumed" | |
| Soft USB switch (SPDIFOUT) | `DF01` | n/a (`0000`!) | `DF01` "assumed" | see §4.2 |
| MS2109S extra timing | – | HTOTAL `C8BD/BE`, VTOTAL `C8BF/C0`, HST `C8C9/CA`, VST `C8CB/CC`, HW `C8CD/CE`, VW `C8CF/D0` | HTOTAL `1CF8/F9`, VTOTAL `1CFA/FB` | |

Sources: `video/ms2109.h:7-42`, `video/ms2109s.h:8-46`, `video/ms2130s.h:8-51`, `video/videohid_register.cpp:188-263, 318-346`.
- Quirks: on MS2109, if pixclk > 189 MHz, double width and height (unless 4096/2160). On MS2130S, a reported 3840×1080 means 3840×2160 (`videohid_register.cpp:349-361`).
- **App hazard, do not copy:** at startup and on every poll, the app reads GPIO0 and writes SPDIFOUT unconditionally (`videohid.cpp:274-292, 359-385`). On MS2109S both addresses are `0x0000`, so it reads and may write XDATA `0x0000` [V code path].

---

## 4. USB-A switching and other hardware features

### 4.1 CH32V208 units (Gen2/Gen3): serial command `0x17`
How the app sends it (`SerialPortManager.cpp:3081-3150, 257, 1466-1471`):
- Frame: `57 AB 00 17 05 00 00 00 00 <op> <sum>`.
- op `00` = to host, `01` = to target, `03` = query.
- Sent fire-and-forget; the query is polled every 1.6 s.

Firmware behaviour (`KM:APP/sd_switch.c:187-224`; `SerialProtocol.cpp:391-432`):
- **Reply:** `57 AB 00 97 01 <state> <sum>`, state `00` = host, `01` = target.
- **Errors:** payload < 5 bytes → `D7` + `E6`. Unknown op → `D7` with len 0 (a firmware bug).
- **What it drives, per board** (`KM:APP/sd_switch.c:11-162`):
  - **Board 1 (KVM-GO):** PA1 is an enable line. The switch drops PA1, waits 30 ms, sets the select line PA7 (high = target), then raises PA1. Initial side comes from PA6. A push-button on PB8 toggles on its rising edge.
  - **Board 2 (Mini-KVM v1.2):** PA7 select only. A physical switch on PA4 is followed on every level change; initial side from PA4.
  - **Board 3 (KeyMod):** not supported.
- The firmware calls this command `CMD_SD_SWITCH`, "SD card routing path". On KVM-GO it is very likely the **microSD reader's host/target mux**. On Mini-KVM v1.2 it is the switchable USB-A port [I].
- **There is no other mass-storage protocol.** The card reader enumerates on whichever side is selected [I].
- **Timing:** the firmware itself needs about 30 ms (KVM-GO). The app adds no delay for CH32V208. After switching, expect the routed device to re-enumerate on the new side [I]. Re-query with op `03` rather than trusting your own state, because the physical button or switch can change it at any time.

### 4.2 Gen1 (MS2109 + CH9329): capture-chip register write
The CH9329 has no switch command; the app uses the capture chip's registers (`ui/mainwindow.cpp:698-732`; `video/videohid_register.cpp:41-50, 120-186, 364-397`).
- **Read the physical switch:** XDATA `DF00` bit0 (1 = target).
- **Set the soft switch:** read-modify-write on XDATA `DF01`:
  1. Read the byte.
  2. Clear both `0x01` and `0x10`.
  3. If routing to target, set `0x01` when the capture firmware version string is ≥ `"24081309"` (string comparison), else `0x10`. The comments say "bit5", but the code uses mask `0x10`, which is bit 4.
  4. Write `[value,00,00,00]` with opcode `B6`.
  5. Read back to verify.
- **Sync rule:** at start, and whenever GPIO0 changes (1 s poll), the app forces SPDIFOUT to match the physical switch. So the physical switch wins on its next change (`videohid.cpp:359-385`).
- **DTR pulse:** the 500 ms "restart switchable USB" pulse (`SerialPortManager.cpp:3039-3073`) is only reachable through `onSwitchableUsbToggle` (`ui/mainwindow.cpp:1784-1795`). Its only caller is commented out (`videohid_register.cpp:399-403`). Treat it as unused, but test whether the target side re-enumerates without it [?].
- CORE uses the same bit-selection logic (`CORE:src/usb_mode/usb_mode_ms21xx.c:105-118`).

### 4.3 Status and info features

| Feature | How | Evidence |
|---|---|---|
| Target USB connected (target powered/booted) | GET_INFO `[1]`. App debounces 2 s, then tries RTS recovery on CH32V208 | `SerialProtocol.cpp:264-275`, `SerialPortManager.cpp:1494-1600` |
| Keyboard LEDs | GET_INFO `[2]` bits 0–2 | same |
| HDMI signal / input timing | §3.4 registers, 1 s poll | `videohid.cpp:359-420` |
| Capture firmware version | §3.4 | `videohid_register.cpp:188-225` |
| CH32V208 board type | GET_INFO `[0]` | `KM:usbd_compostie_km.c:128-150` |
| CH32V208 firmware version | KM's header says GET_INFO carries it, but the implementation puts the board id there [?] | `KM:APP/include/usbd_composite_km.h:43` vs `KM:APP/usbd_compostie_km.c:136` |
| Temperature | `18` (KVM builds with DS18B20); not used by app, format not analysed [?] | `KM:usbd_compostie_km.c:292-295` |
| Audio switching | **none found.** Audio is the capture chip's standard UAC interface. KM UAC modes are compiled out ("TEMP: Disable UAC") | `KM:APP/include/Version_selection.h` |

### 4.4 EDID
- The EDID is **embedded in the capture chip's firmware image**: MS2109 I²C EEPROM, MS2130S SPI flash. There is no live EDID register in the app.
- **Reading:**
  - Read the 4-byte header with `E5`. Image size = header bytes 2–3 (big-endian) + 52.
  - Read the image 1 byte at a time (5 ms between reads, 3 retries).
  - Search for `00 FF FF FF FF FF FF 00` (`videohid_eeprom.cpp:13-112`, `ui/advance/edid/edidutils.cpp:7-16`).
- **Writing** (rename display, set serial, change resolutions):
  - Patch descriptors `FC`/`FF` and the CEA video data block.
  - Fix the EDID checksum and the 16-bit big-endian image checksum in the last 2 bytes, which is the old sum plus the byte delta (`ui/advance/edid/edidprocessor.cpp:141-147`, `firmwareutils.cpp:8-33`).
  - Rewrite the **whole firmware image**. This is a flash write: **high risk.**

### 4.5 USB work mode `0x30` (CH32V208 firmware only; not used by the app)
- Sub-op in payload `[0]`:
  - `00` query.
  - `01` set: `[1]` mode, `[2..3]` flags little-endian. Modes: 1 HID+ACM, 2 HID+UAC+ACM, 3 HID+ACM bridge, 4 HID+ECM bridge, 5 HID+UAC+ECM, 6 HID+ACM+ECM.
  - `02` clear.
  - `03` reboot.
- Reply, 12 bytes: status, compiled mode, active mode, stored mode, status, flags (2 bytes LE), capability mask (4 bytes LE), 0.
- Writes flash and changes the host-side USB personality (`KM:usbd_compostie_km.c:152-207`, `KM:APP/include/usb_work_mode.h:4-9`). **Avoid.**

---

## 5. Firmware updates (summary only: stay away)

| Target | Interface | Mechanism | Evidence |
|---|---|---|---|
| MS2109 capture | vendor hidraw | Byte-by-byte EEPROM write with `E6` (image downloaded from the vendor) | `videohid_eeprom.cpp:138-260`, `video/firmware/FirmwareNetworkClient.cpp` |
| MS2130S capture | vendor hidraw | GPIO/SFR setup (`C5`/`C6`, `B6` to `F01F`), `F4` (enters program mode), `FB` sector erase, `FD` poll, `E7` + 4096-byte feature reports with report ID `03`. Recovery device `345F:0001` | `videohidchip.cpp:361-787` |
| CH32V208 | WCH ISP bootloader `1A86/4348:55E0` (hold BOOT while plugging in), libusb bulk | WCH ISP protocol (same as ch32-rs/wchisp) | `wch/`, `docs/ch32_firmware_flashing.md` |
| CH9329 | – | not updatable [I]; only config writes (`09`/`0B`/`0C`) | – |

Never send:
- HID opcodes `B6` (except `DF01` on Gen1), `C6`, `E6`, `E7`, `F4`, `F8`, `FB`, `FC`.
- Serial `09`/`0B`/`0C` (unless you mean to change CH9329 config), `23`, `30`, `31`.
- Don't hold RTS asserted.
