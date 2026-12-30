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
aprs=/etc/aprsclients/APRSGateway.ini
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

backup=$(mktemp -d /root/dstargateway.XXXXXX)
echo "Backup directory: $backup"
[ -f "$aprs" ] && [ -r "$aprs" ] || aprs=""
# Read any manual passcode directly from the terminal, never from argv.
prepare_config() (
    interactive=0
    if [ -t 0 ]; then
        saved=$(stty -g)
        trap 'stty "$saved"' EXIT
        trap 'exit 1' HUP INT TERM
        stty -echo
        interactive=1
    fi
    awk -v aprsFile="$aprs" -v interactive="$interactive" \
        -f scripts/pistar-ircddb.awk "$config"
)
prepare_config > "$backup/new.ini"
cp -p "$binary" "$backup/dstargateway"
cp -p "$config" "$backup/DStarGateway.ini"

# Stage both upgrades and restores on the same filesystem as the executable.
stage=$(mktemp -d "${binary}.XXXXXX")
# Keep the original executable for rollback until the replacement succeeds.
ln "$binary" "$stage/original" || { rmdir "$stage"; exit 1; }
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
    exit 1
}

trap rollback EXIT
trap 'exit 1' HUP INT TERM
install -m 755 "$build" "$stage/dstargateway"
if ! cmp -s "$backup/new.ini" "$config"; then
    cat "$backup/new.ini" > "$config"
fi
mv -f "$stage/dstargateway" "$binary"
trap - EXIT HUP INT TERM
rm -f "$stage/original"
rmdir "$stage"
echo "Gateway installed. When the hotspot is idle, run this command to load the new binary."
echo "sudo rc-service pistar-mcp restart"
