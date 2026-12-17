#!/usr/bin/env bash
# List video capture devices: USB link speed, stable path, HDMI audio input, and every
# format, size and frame rate. Needs v4l2-ctl (v4l-utils).
# Usage: list-capture-cards.sh [DEVICE...]   (default: all /dev/video*)
set -euo pipefail
shopt -s nullglob

if ! command -v v4l2-ctl >/dev/null; then
    echo "error: v4l2-ctl not found, install v4l-utils" >&2
    exit 1
fi

(($#)) || set -- /dev/video*

found=0
for arg in "$@"; do
    if ! dev=$(realpath "$arg" 2>/dev/null) ||
        ! formats=$(v4l2-ctl -d "$dev" --list-formats-ext 2>/dev/null); then
        echo "warning: cannot read $arg, skipping" >&2
        continue
    fi
    grep -q 'Size:' <<<"$formats" || continue  # metadata-only node, every UVC device has one
    found=1

    node=/sys/class/video4linux/$(basename "$dev")
    usb=$(realpath "$node/device/..")
    echo "$dev  $(cat "$node/name")"
    [[ -f $usb/idVendor ]] &&
        echo "  usb:    $(cat "$usb/idVendor"):$(cat "$usb/idProduct"), $(cat "$usb/speed") Mbit/s"
    for link in /dev/v4l/by-id/*; do
        [[ $(realpath "$link") == "$dev" ]] && echo "  path:   $link"
    done
    for card in "$usb"/*/sound/card*; do
        echo "  audio:  hw:CARD=$(cat "$card/id")"
    done

    # One line per format, then one line per size with all its frame rates. Sizes and frame
    # rates can be ranges: "Stepwise 48x32 - 1920x1080 with step 8/8", "(5.000-60.000 fps)".
    awk '/\]: / { flush(); sub(/.*\]: /, ""); print "  format: " $0 }
         /Size:/ { flush(); sub(/.*Size: [A-Za-z]+ /, ""); sub(/ with step.*/, "")
                   size = $0; rates = "" }
         /Interval:/ { sub(/.*\(/, ""); sub(/ fps.*/, ""); n = split($0, r, "-")
                       rates = rates " " r[1] + 0 (n > 1 ? "-" (r[2] + 0) : "") }
         function flush() {
             if (size) print "    " (rates ? sprintf("%-10s", size) rates " fps" : size)
             size = ""
         }
         END { flush() }' <<<"$formats"
    echo
done

if ((!found)); then
    echo "no capture devices found, check that the card is plugged in and you can access /dev/video*" >&2
    exit 1
fi
