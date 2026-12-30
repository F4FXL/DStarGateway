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
rc-service dstargateway status || fail "Start the existing gateway before upgrading"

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

# Recover the previous installation if copying or starting fails.
rollback() {
    trap - EXIT HUP INT TERM
    echo "Installation failed. Restoring from $backup" >&2
    rc-service dstargateway stop || true
    cp -p "$backup/dstargateway" "$binary"
    cp -p "$backup/DStarGateway.ini" "$config"
    for file in "$backup"/audio/*; do
        [ ! -f "$file" ] || cp -p "$file" "$data/"
    done
    while read -r name; do rm -f "$data/$name"; done < "$backup/added"
    rc-service dstargateway start
    exit 1
}

rc-service dstargateway stop
trap rollback EXIT HUP INT TERM
install -m 755 "$build" "$binary"
for source in Data/??_*.ambe Data/??_*.indx; do
    install -m 644 "$source" "$data/"
done
if ! cmp -s "$backup/new.ini" "$config"; then
    cat "$backup/new.ini" > "$config"
fi
rc-service dstargateway start
sleep 2
rc-service dstargateway status
trap - EXIT HUP INT TERM
