#!/usr/bin/env python3
"""Inspect and configure a WCH CH9329 over its serial protocol.

`configure` sets the chip up the way uvc-kvm-viewer expects it: work mode 2 (keyboard +
mouse) at 115200 baud. `set` changes only the settings you pass and keeps everything else.

Settings are stored in the chip's flash and applied with a chip reset, which this tool sends.
"""
import argparse
import errno
import glob
import os
import sys
import termios
import time

PROJECT_WORK_MODE = 2
PROJECT_BAUD = 115200

BAUDS = {
    1200: termios.B1200, 2400: termios.B2400, 4800: termios.B4800, 9600: termios.B9600,
    19200: termios.B19200, 38400: termios.B38400, 57600: termios.B57600, 115200: termios.B115200,
}
PROBE_ORDER = (115200, 9600, 57600, 38400, 19200, 4800, 2400, 1200)

CMD_GET_INFO = 0x01
CMD_GET_PARA_CFG = 0x08
CMD_SET_PARA_CFG = 0x09
CMD_GET_USB_STRING = 0x0A
CMD_SET_DEFAULT_CFG = 0x0C
CMD_RESET = 0x0F

ERRORS = {
    0xE1: "serial receive timeout", 0xE2: "bad frame header", 0xE3: "unknown command",
    0xE4: "checksum mismatch", 0xE5: "invalid parameter", 0xE6: "operation failed",
}
WORK_MODES = {
    0: "keyboard + media keys + mouse + custom HID",
    1: "keyboard only",
    2: "keyboard + media keys + mouse",
    3: "custom HID only",
}
SERIAL_MODES = {0: "protocol", 1: "ASCII", 2: "transparent"}
USB_STRINGS = {0: "manufacturer", 1: "product", 2: "serial number"}


class NoReply(Exception):
    pass


class Chip:
    def __init__(self, path, baud, address):
        self.address = address
        self.fd = os.open(path, os.O_RDWR | os.O_NOCTTY)
        a = termios.tcgetattr(self.fd)
        a[0] = a[1] = a[3] = 0                # raw: no input, output or line processing
        a[2] = termios.CS8 | termios.CREAD | termios.CLOCAL
        a[4] = a[5] = BAUDS[baud]
        a[6][termios.VMIN], a[6][termios.VTIME] = 0, 3   # reads time out after 300 ms
        termios.tcsetattr(self.fd, termios.TCSANOW, a)
        termios.tcflush(self.fd, termios.TCIOFLUSH)

    def close(self):
        if self.fd is not None:
            os.close(self.fd)
            self.fd = None

    def command(self, cmd, data=b""):
        """Send one command frame and return the payload of the chip's reply."""
        # 57 AB <addr> <cmd> <len> <data...> <sum>, sum = low byte of all preceding bytes
        frame = bytes([0x57, 0xAB, self.address, cmd, len(data)]) + data
        os.write(self.fd, frame + bytes([sum(frame) & 0xFF]))
        # Read until we have the 5-byte header, then until len data bytes + checksum arrived.
        reply = b""
        while len(reply) < 5 or len(reply) < 6 + reply[4]:
            chunk = os.read(self.fd, 64)
            if not chunk:                     # 300 ms without a byte (VTIME)
                raise NoReply(f"no reply to command 0x{cmd:02x}")
            reply += chunk
        reply = reply[:6 + reply[4]]          # drop anything read past this frame
        if reply[:2] != b"\x57\xab" or sum(reply[:-1]) & 0xFF != reply[-1]:
            raise NoReply(f"garbled reply to command 0x{cmd:02x}: {reply.hex(' ')}")
        # The reply's command byte is the request's with bit 7 set (0x80, "this is a reply"),
        # plus bit 6 (0xC0 in total) when the chip rejected it. An error reply carries one
        # data byte, the error code.
        if reply[3] == cmd | 0xC0:
            code = reply[5]
            sys.exit(f"Command 0x{cmd:02x} failed: {ERRORS.get(code, f'error 0x{code:02x}')}")
        if reply[3] != cmd | 0x80:
            raise NoReply(f"unexpected reply to command 0x{cmd:02x}: {reply.hex(' ')}")
        return reply[5:-1]                    # payload only: strip header and checksum

    def check_status(self, cmd, data=b""):
        status = self.command(cmd, data)[0]
        if status != 0:
            sys.exit(f"Command 0x{cmd:02x} failed: {ERRORS.get(status, f'error 0x{status:02x}')}")


def find_port():
    ports = sorted(glob.glob("/dev/serial/by-id/*"))
    if len(ports) == 1:
        return ports[0]
    if not ports:
        sys.exit("No serial ports found in /dev/serial/by-id. Pass one with --port.")
    sys.exit("Several serial ports found, pick one with --port:\n  " + "\n  ".join(ports))


def connect(port, baud, address):
    """Open the port at the given baud rate, or try every rate until the chip answers."""
    for b in (baud,) if baud else PROBE_ORDER:
        chip = Chip(port, b, address)
        try:
            chip.command(CMD_GET_INFO)
            return chip, b
        except NoReply:
            chip.close()
    tried = baud or ", ".join(map(str, PROBE_ORDER))
    sys.exit(f"No CH9329 answered on {port} (address {address}, baud {tried}).\n"
             "Is the target end of the cable plugged in, and is the chip in protocol mode?")


def describe(cfg):
    """The settings this tool knows about, as printable values."""
    def mode(b, names, pins):
        # Bit 7 set: the pins decide (mode 0 when unconnected), the low bits are unused.
        if b & 0x80:
            return f"chosen by the {pins} pins (mode 0 when not connected)"
        return f"{b} ({names.get(b, '?')})"
    return {
        "work mode": mode(cfg[0], WORK_MODES, "MODE"),
        "serial mode": mode(cfg[1], SERIAL_MODES, "CFG"),
        "address": f"{cfg[2]}",
        "baud": f"{int.from_bytes(cfg[3:7], 'big')}",
        "USB VID": f"0x{int.from_bytes(cfg[11:13], 'little'):04x}",
        "USB PID": f"0x{int.from_bytes(cfg[13:15], 'little'):04x}",
    }


def print_raw(cfg):
    for off in range(0, len(cfg), 16):
        print(f"  {off:2d}: {cfg[off:off + 16].hex(' ')}")


def config_after_reset(port, baud, address):
    """Wait for the chip to restart, then read its configuration on a freshly opened port."""
    time.sleep(1)
    chip = Chip(port, baud, address)
    try:
        return chip.command(CMD_GET_PARA_CFG)
    except NoReply:
        sys.exit(f"The chip does not answer at {baud} baud after the reset.")
    finally:
        chip.close()


def cmd_show(chip, args):
    info = chip.command(CMD_GET_INFO)
    cfg = chip.command(CMD_GET_PARA_CFG)
    version = f"V1.{info[0] - 0x30}" if 0x30 <= info[0] <= 0x39 else f"0x{info[0]:02x}"
    leds = [name for bit, name in ((1, "Num"), (2, "Caps"), (4, "Scroll")) if info[2] & bit]
    fields = {
        "firmware": version,
        "target USB": "enumerated" if info[1] else "not connected",
        "lock LEDs": ", ".join(leds) or "none",
        **describe(cfg),
    }
    for index, name in USB_STRINGS.items():
        s = chip.command(CMD_GET_USB_STRING, bytes([index]))
        text = s[2:2 + s[1]]
        value = "chip default" if not text or all(c == 0xFF for c in text) else repr(text.decode("latin-1"))
        fields[f"USB {name}"] = value
    for key, value in fields.items():
        print(f"{key + ':':19} {value}")
    if args.raw:
        print("parameter block:")
        print_raw(cfg)


def write_config(chip, port, cfg, new, dry_run=False, force=False):
    """Show what changes from cfg to new, then write, apply and verify it."""
    old_desc, new_desc = describe(cfg), describe(new)
    changes = [f"{k}: {old_desc[k]} -> {new_desc[k]}" for k in old_desc if old_desc[k] != new_desc[k]]
    if not changes:
        print("Already set, nothing to write.")
        return
    print("Changes:\n  " + "\n  ".join(changes))
    leaves_protocol_mode = not new[1] & 0x80 and new[1] != 0
    if leaves_protocol_mode and not force:
        sys.exit("Refusing to leave protocol mode: this tool and uvc-kvm-viewer rely on it, and "
                 "undoing it needs the chip's SET pin. Pass --serial-mode 0, or --force.")
    baud = int.from_bytes(new[3:7], "big")
    if baud == 115200 and cfg[3:7] != new[3:7]:
        print("Note: 115200 baud only works when the chip runs from 5 V.")
    if dry_run:
        print("Dry run, nothing written.")
        return

    chip.check_status(CMD_SET_PARA_CFG, bytes(new))
    chip.command(CMD_RESET)
    chip.close()
    print("Written and applied.")

    if leaves_protocol_mode:
        print("The chip has left protocol mode, so the result cannot be read back.")
        return
    check = config_after_reset(port, baud, new[2])
    if check[2:] != new[2:] or check[0] & 0x7F != new[0] & 0x7F:
        print("Warning: the chip reports a different configuration than was written:")
        print_raw(check)
        sys.exit(1)
    print("Verified.")


def cmd_configure(chip, args):
    cfg = chip.command(CMD_GET_PARA_CFG)
    new = bytearray(cfg)
    new[0] = PROJECT_WORK_MODE
    new[3:7] = PROJECT_BAUD.to_bytes(4, "big")
    write_config(chip, args.port, cfg, new, args.dry_run)


def cmd_set(chip, args):
    cfg = chip.command(CMD_GET_PARA_CFG)
    new = bytearray(cfg)
    if args.work_mode is not None:
        new[0] = args.work_mode
    if args.serial_mode is not None:
        new[1] = args.serial_mode
    if args.address is not None:
        new[2] = args.address
    if args.baud is not None:
        new[3:7] = args.baud.to_bytes(4, "big")
    if args.vid is not None:
        new[11:13] = args.vid.to_bytes(2, "little")
    if args.pid is not None:
        new[13:15] = args.pid.to_bytes(2, "little")
    write_config(chip, args.port, cfg, new, args.dry_run, args.force)


def cmd_factory_reset(chip, args):
    try:
        chip.check_status(CMD_SET_DEFAULT_CFG)
    except NoReply:
        pass  # the chip switches to 9600 baud halfway through its reply
    chip.close()
    time.sleep(0.5)
    chip = Chip(args.port, 9600, 0)
    try:
        chip.command(CMD_RESET)  # re-enumerate on the target with the default USB functions
    except NoReply:
        sys.exit("The chip does not answer at 9600 baud after the factory reset.")
    finally:
        chip.close()
    cfg = config_after_reset(args.port, 9600, 0)
    print(f"Factory defaults restored: work mode {describe(cfg)['work mode']}, 9600 baud.")


def int_range(lo, hi):
    def parse(text):
        value = int(text, 0)
        if not lo <= value <= hi:
            raise argparse.ArgumentTypeError(f"must be between {lo} and {hi}")
        return value
    return parse


def main():
    p = argparse.ArgumentParser(description=__doc__,
                                formatter_class=argparse.RawDescriptionHelpFormatter)
    p.add_argument("-p", "--port", help="serial port (default: the only one in /dev/serial/by-id)")
    p.add_argument("--current-baud", type=int, choices=BAUDS, metavar="BAUD",
                   help="the chip's current baud rate (default: try all)")
    p.add_argument("--current-address", type=int_range(0, 254), default=0, metavar="ADDR",
                   help="the chip's current serial address (default: 0)")
    sub = p.add_subparsers(dest="command", metavar="COMMAND")

    s = sub.add_parser("show", help="print the chip's state and configuration (default)")
    s.add_argument("--raw", action="store_true", help="also dump the 50-byte parameter block")
    s.set_defaults(func=cmd_show)

    s = sub.add_parser("configure", help=f"set this project's settings: work mode "
                                          f"{PROJECT_WORK_MODE} at {PROJECT_BAUD} baud")
    s.add_argument("-n", "--dry-run", action="store_true", help="show the changes, write nothing")
    s.set_defaults(func=cmd_configure)

    set_parser = s = sub.add_parser(
        "set", help="change specific settings",
        description="Change the settings given as options. Everything else is kept.")
    s.add_argument("--work-mode", type=int, choices=WORK_MODES,
                   help="USB functions: " + ", ".join(f"{k} = {v}" for k, v in WORK_MODES.items()))
    s.add_argument("--baud", type=int, choices=BAUDS, metavar="BAUD",
                   help=f"baud rate, one of {', '.join(map(str, BAUDS))}")
    s.add_argument("--serial-mode", type=int, choices=SERIAL_MODES,
                   help="0 = protocol, 1 = ASCII, 2 = transparent. Anything but 0 makes the "
                        "chip unusable for uvc-kvm-viewer and needs --force")
    s.add_argument("--address", type=int_range(0, 254), help="serial address (0-254)")
    s.add_argument("--vid", type=int_range(0, 0xFFFF), help="USB vendor ID, e.g. 0x1a86")
    s.add_argument("--pid", type=int_range(0, 0xFFFF), help="USB product ID, e.g. 0xe129")
    s.add_argument("--force", action="store_true", help="allow leaving protocol mode")
    s.add_argument("-n", "--dry-run", action="store_true", help="show the changes, write nothing")
    s.set_defaults(func=cmd_set)

    s = sub.add_parser("factory-reset", help="restore factory defaults")
    s.set_defaults(func=cmd_factory_reset)

    args = p.parse_args()
    if not args.command:
        args = p.parse_args(sys.argv[1:] + ["show"])
    settings = ("work_mode", "baud", "serial_mode", "address", "vid", "pid")
    if args.command == "set" and all(getattr(args, k) is None for k in settings):
        set_parser.error("give at least one setting to change, or use `configure`")
    args.port = args.port or find_port()

    try:
        chip, baud = connect(args.port, args.current_baud, args.current_address)
    except OSError as e:
        hint = " (in use by another program?)" if e.errno == errno.EBUSY else ""
        sys.exit(f"Cannot open {args.port}: {e.strerror}{hint}")
    print(f"CH9329 on {args.port} at {baud} baud, address {args.current_address}")
    try:
        args.func(chip, args)
    except NoReply as e:
        sys.exit(f"Lost contact with the chip: {e}")
    finally:
        chip.close()


if __name__ == "__main__":
    main()
