#!/bin/sh
set -eu
dir=/home/pi/.trailmate_cardputer_zero/aprs
profile=/usr/local/libexec/trailmate-k10-local/profile.py
test -d "$dir"
/usr/bin/inotifywait -qm -e open,close_write,moved_to,moved_from,delete,delete_self,move_self --format '%e %f' "$dir" |
{
    /usr/bin/python3 -I "$profile" sync
    while read -r event file; do
        case "$event $file" in
            "OPEN writer.lock"|CLOSE_WRITE*" writer.lock"|MOVED_TO*" radio.bin"|MOVED_FROM*" radio.bin"|"DELETE radio.bin"|CLOSE_WRITE*" radio.bin")
                /usr/bin/python3 -I "$profile" sync ;;
            DELETE_SELF*|MOVE_SELF*) exit 1 ;;
        esac
    done
    exit 1
}
