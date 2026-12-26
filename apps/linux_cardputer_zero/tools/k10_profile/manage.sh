#!/bin/sh
set -eu
test "$(id -u)" = 0
cd "$(dirname "$0")"
unit=trailmate-k10-local.service
dir=/usr/local/libexec/trailmate-k10-local
config=/etc/trailmate-k10-local.conf
case "$1" in
install)
    test "$#" = 3
    test "$(id -u pi)" = 1000
    test -x /usr/bin/inotifywait
    test -x /usr/sbin/iw
    test -d /home/pi/.trailmate_cardputer_zero/aprs
    test ! -e "$dir"
    test ! -e "$config"
    test ! -e "/etc/systemd/system/$unit"
    for mac in "$2" "$3"; do
        test "${#mac}" = 17
        printf '%s\n' "$mac" | grep -Eq '^([0-9a-fA-F]{2}:){5}[0-9a-fA-F]{2}$'
    done
    test "$(bluetoothctl list | awk 'NR==1 {print $2}')" = "$2"
    systemd-analyze verify "./$unit"
    install -d -m755 "$dir"
    install -m644 profile.py watch.sh "$dir/"
    printf '%s %s\n' "$2" "$3" > "$config"
    install -m644 "$unit" /etc/systemd/system/
    systemctl daemon-reload
    systemctl enable --now "$unit"
    ;;
remove)
    test -f "$config"
    cmp "$unit" "/etc/systemd/system/$unit"
    cmp profile.py "$dir/profile.py"
    cmp watch.sh "$dir/watch.sh"
    systemctl disable --now "$unit"
    rm -- "/etc/systemd/system/$unit" "$dir/profile.py" "$dir/watch.sh" "$config"
    rmdir "$dir"
    systemctl daemon-reload
    ;;
*) exit 2 ;;
esac
