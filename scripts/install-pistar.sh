#
#   Copyright (C) 2026 by Geoffrey Merck F4FXL / KC3FRA
#
#   This program is free software; you can redistribute it and/or modify
#   it under the terms of the GNU General Public License as published by
#   the Free Software Foundation; either version 2 of the License, or
#   (at your option) any later version.
#
#   This program is distributed in the hope that it will be useful,
#   but WITHOUT ANY WARRANTY; without even the implied warranty of
#   MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
#   GNU General Public License for more details.
#
#   You should have received a copy of the GNU General Public License
#   along with this program; if not, write to the Free Software
#   Foundation, Inc., 675 Mass Ave, Cambridge, MA 02139, USA.
#

set -eu
binary=/usr/bin/dstargateway
config=/etc/dstarclients/DStarGateway.ini
data=/usr/share/dstarclients
build=DStarGateway/dstargateway

fail() {
    echo "$*" >&2
    exit 1
}

[ "$(id -u)" = 0 ] || fail "Run sudo make install-pistar"
[ -x "$binary" ] && [ -f "$config" ] && [ -d "$data" ] ||
    fail "Expected an existing Pi-Star OS dstarclients installation"
[ -x "$build" ] && "$build" --version | grep -q 'MQTT Support: yes' ||
    fail "Build DStarGateway/dstargateway with USE_MQTT=1 first"
# A failed stop may leave a running gateway even when OpenRC reports crashed.
# Never ask OpenRC to restart over an instance it cannot identify.
pidfile=/run/dstargateway.pid
gateway_pid() {
    pidof dstargateway || :
}
check_gateway() {
    [ -n "$1" ] && [ "$1" = "$(cat "$pidfile" 2>/dev/null)" ] &&
        [ "/proc/$1/exe" -ef "$binary" ]
}
running=$(gateway_pid)
if [ -n "$running" ] && ! check_gateway "$running"; then
    fail "Check running dstargateway PID(s) $running against $pidfile and $binary before upgrading"
fi

backup=$(mktemp -d /root/dstargateway.XXXXXX)
echo "Backup directory: $backup"
awk -f scripts/pistar-ircddb.awk "$config" > "$backup/new.ini"
mkdir "$backup/audio"
cp -p "$binary" "$backup/dstargateway"
cp -p "$config" "$backup/DStarGateway.ini"
: > "$backup/added"
for source in Data/??_*.ambe Data/??_*.indx; do
    name=${source##*/}
    [ -f "$source" ] || fail "Missing language files"
    if [ -f "$data/$name" ]; then
        cp -p "$data/$name" "$backup/audio/"
    else
        echo "$name" >> "$backup/added"
    fi
done

# Stage both upgrades and restores on the same filesystem as the executable.
stage=$(mktemp -d "${binary}.XXXXXX")
# Keep the original inode so a failed restart can restore a still-running binary.
ln "$binary" "$stage/original" || { rmdir "$stage"; exit 1; }
restarting=false
rollback() {
    trap - EXIT HUP INT TERM
    echo "Installation failed. Restoring from $backup" >&2
    if [ "$stage/original" -ef "$binary" ]; then
        rm -f "$stage/original"
    else
        mv -f "$stage/original" "$binary"
    fi
    rm -f "$stage/dstargateway"
    rmdir "$stage"
    cp -p "$backup/DStarGateway.ini" "$config"
    for file in "$backup"/audio/*; do
        [ ! -f "$file" ] || cp -p "$file" "$data/"
    done
    while read -r name; do rm -f "$data/$name"; done < "$backup/added"
    if [ "$restarting" = true ] && [ -n "$running" ]; then
        if [ -z "$(gateway_pid)" ]; then
            rc-service dstargateway restart
        else
            echo "Files restored. Check the running gateway before retrying." >&2
        fi
    fi
    exit 1
}

trap rollback EXIT
trap 'exit 1' HUP INT TERM
install -m 755 "$build" "$stage/dstargateway"
for source in Data/??_*.ambe Data/??_*.indx; do
    install -m 644 "$source" "$data/"
done
if ! cmp -s "$backup/new.ini" "$config"; then
    cat "$backup/new.ini" > "$config"
fi
mv -f "$stage/dstargateway" "$binary"
restarting=true
rc-service dstargateway restart
sleep 2
rc-service dstargateway status
check_gateway "$(gateway_pid)" || fail "OpenRC did not start the installed gateway"
trap - EXIT HUP INT TERM
rm -f "$stage/original"
rmdir "$stage"
