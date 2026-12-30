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

# Keep the original text, including comments and unrelated credentials.
function fail(message) {
    print message > "/dev/stderr"
    failed = 1
    exit 1
}
{
    lines[NR] = $0
    line = tolower($0)
    sub(/#.*/, "", line)
    sub(/^[[:space:]]+/, "", line)
    sub(/[[:space:]]+$/, "", line)
    if (line ~ /^\[/) {
        slot = 0
        section = line
        if (section == "[log]") {
            if (logSection) fail("Duplicate Log section")
            logSection = NR
        }
        if (line ~ /^\[ircddb[ _][1-4]\]$/) {
            slot = substr(line, 9, 1) + 0
            if (seen[slot]++) fail("Duplicate ircDDB section")
        }
        next
    }
    if (!index(line, "=")) next
    key = value = line
    sub(/[[:space:]]*=.*/, "", key)
    sub(/^[^=]*=[[:space:]]*/, "", value)
    if (section ~ /^\[(general|gateway)\]$/ && key == "ipmode" && value != "dual")
        fail("Set IPMode=dual before installing")
    if (section == "[paths]" && key == "data") {
        data = $0
        sub(/^[^=]*=[[:space:]]*/, "", data)
        sub(/#.*/, "", data)
        sub(/[[:space:]]+$/, "", data)
    }
    if (section == "[log]" && key == "filelevel") {
        if (fileLevel) fail("Duplicate Log.FileLevel")
        fileLevel = NR
    }
    if (!slot) next
    if (pos[slot,key]) fail("Duplicate ircDDB key")
    pos[slot,key] = NR
    field[slot,key] = value
}
function replaceValue(n, value) {
    sub(/=[^#]*/, "=" value (index(lines[n], "#") ? " " : ""), lines[n])
}
END {
    if (failed) exit 1
    if (data !~ /^\/usr\/share\/dstarclients\/?$/)
        fail("Expected Data=/usr/share/dstarclients/ in [Paths]")
    host = "ircv6.openquad.net"
    for (i = 1; i <= 4; i++) {
        if (!seen[i]) {
            if (!unused) unused = i
            continue
        }
        enabled = field[i,"enabled"]
        if (field[i,"hostname"] == host) {
            if (existing) fail("Multiple IPv6 QuadNet sections")
            existing = i
        } else if (!blank && enabled ~ /^(0|false)$/ && pos[i,"hostname"] &&
                   field[i,"hostname"] == "" && field[i,"username"] == "" && field[i,"password"] == "")
            blank = i
    }
    target = existing ? existing : blank
    if (target) {
        if (!pos[target,"enabled"]) fail("Missing Enabled in IPv6 QuadNet section")
        if (field[target,"enabled"] !~ /^(1|true)$/)
            replaceValue(pos[target,"enabled"], "1")
        if (!existing) replaceValue(pos[target,"hostname"], host)
    } else if (!unused) fail("No free ircDDB section. Configure IPv6 QuadNet manually.")

    # Pi-Star uses MQTT and does not provision a gateway log directory.
    if (fileLevel) replaceValue(fileLevel, "none")
    for (i = 1; i <= NR; i++) {
        print lines[i]
        if (i == logSection && !fileLevel) print "FileLevel=none"
    }
    if (!logSection) print "\n[Log]\nFileLevel=none"
    if (!target) print "\n[IRCDDB " unused "]\nEnabled=1\nHostname=" host
}
