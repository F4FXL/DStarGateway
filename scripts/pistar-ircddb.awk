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
        if (section == "[aprs]") {
            if (aprsSection) fail("Duplicate APRS section")
            aprsSection = NR
        }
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
    if (section ~ /^\[(general|gateway)\]$/ && key == "callsign")
        gatewayCall = baseCall(value)
    if (section ~ /^\[repeater[ _]1\]$/ && value ~ /^[+-]?0+([.]0+)?$/) {
        if (key == "latitude") zeroLatitude = NR
        if (key == "longitude") zeroLongitude = NR
    }
    if (section == "[aprs]" && key ~ /^(enabled|hostname|port|password)$/) {
        if (aprsLine[key]) fail("Duplicate APRS key")
        aprsLine[key] = NR
        aprs[key] = value
    }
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
function baseCall(call) {
    sub(/[-[:space:]].*$/, "", call)
    return tolower(call)
}
# Read only APRSGateway's own callsign and APRS-IS connection settings.
# In particular, never take Password from the MQTT section.
function readAPRS(path,    line, group, k, seenKey) {
    while ((getline line < path) > 0) {
        sub(/#.*/, "", line)
        sub(/^[[:space:]]+/, "", line)
        sub(/[[:space:]]+$/, "", line)
        if (line ~ /^\[/) group = tolower(line)
        if (!index(line, "=")) continue
        k = tolower(line)
        sub(/[[:space:]]*=.*/, "", k)
        if (!(group == "[general]" && k == "callsign") &&
            !(group == "[aprs-is]" && k ~ /^(server|port|password)$/)) continue
        if (seenKey[k]++) return 0
        sub(/^[^=]*=[[:space:]]*/, "", line)
        source[k] = line
    }
    close(path)
    return gatewayCall != "" && baseCall(source["callsign"]) == gatewayCall &&
           source["password"] ~ /^[0-9]+$/ && length(source["password"]) <= 5 &&
           source["password"] != "9999" &&
           (source["server"] == "" || source["server"] ~ /^[a-zA-Z0-9.:-]+$/) &&
           (source["port"] == "" || (source["port"] ~ /^[0-9]+$/ &&
            source["port"] + 0 >= 1 && source["port"] + 0 <= 65535))
}
function setAPRS(key, value,    k) {
    k = tolower(key)
    if (aprs[k] != "") return
    if (aprsLine[k]) replaceValue(aprsLine[k], value)
    else additions = additions "\n" key "=" value
}
function configureAPRS(    pass, server, port) {
    if (aprs["enabled"] ~ /^(0|false)$/) return
    if (aprs["password"] != "") {
        setAPRS("Enabled", "1")
        return
    }

    if (aprsFile != "" && readAPRS(aprsFile)) {
        pass = source["password"]
        server = source["server"]
        port = source["port"]
    } else if (interactive) {
        print "APRS-IS passcode (Enter to skip): " > "/dev/stderr"
        if ((getline pass < "/dev/stdin") <= 0) pass = ""
        if (pass != "" && (pass !~ /^[0-9]+$/ || length(pass) > 5))
            fail("Invalid APRS-IS passcode. Enter up to five digits.")
    }
    if (pass == "") {
        print "No APRS-IS passcode. APRS messaging will be unavailable." > "/dev/stderr"
        return
    }
    setAPRS("Enabled", "1")
    setAPRS("Hostname", server != "" ? server : "rotate.aprs2.net")
    setAPRS("Port", port != "" ? port : "14580")
    setAPRS("Password", pass)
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

    configureAPRS()

    # Empty coordinates inherit the gateway position. Either zero alone is valid.
    if (zeroLatitude && zeroLongitude) {
        replaceValue(zeroLatitude, "")
        replaceValue(zeroLongitude, "")
    }

    # Pi-Star uses MQTT and does not provision a gateway log directory.
    if (fileLevel) replaceValue(fileLevel, "none")
    for (i = 1; i <= NR; i++) {
        print lines[i]
        if (i == aprsSection && additions != "") print substr(additions, 2)
        if (i == logSection && !fileLevel) print "FileLevel=none"
    }
    if (!aprsSection && additions != "") print "\n[APRS]" additions
    if (!logSection) print "\n[Log]\nFileLevel=none"
    if (!target) print "\n[IRCDDB " unused "]\nEnabled=1\nHostname=" host
}
