#!/usr/bin/env bash
# List video capture devices: USB link speed, stable path, HDMI audio input, and every
# format, size and frame rate. Needs v4l2-ctl (v4l-utils).
# Usage: list-capture-cards.sh [DEVICE...]   (default: all /dev/video*)
set -euo pipefail
shopt -s nullglob
(($#)) || set -- /dev/video*

for dev in "$@"; do
    dev=$(realpath "$dev")
    formats=$(v4l2-ctl -d "$dev" --list-formats-ext 2>/dev/null) || continue
    grep -q 'Size:' <<<"$formats" || continue  # metadata-only node, every UVC device has one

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

    # One line per format, then one line per size with all its frame rates.
    awk '/\]: / { flush(); sub(/.*\]: /, ""); print "  format: " $0 }
         /Size:/ { flush(); line = sprintf("    %-10s", $3) }
         /Interval:/ { sub(/\(/, "", $4); line = line " " $4 + 0 }
         function flush() { if (line) print line " fps"; line = "" }
         END { flush() }' <<<"$formats"
    echo
done
