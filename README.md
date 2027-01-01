<!-- Copyright (c) 2021-2026 by Geoffrey Merck F4FXL / KC3FRA -->

[![F4FXL](https://circleci.com/gh/F4FXL/DStarGateway.svg?style=svg)](https://app.circleci.com/pipelines/github/F4FXL/DStarGateway?filter=all)
- [1. Introduction](#1-introduction)
- [2. Current State](#2-current-state)
  - [2.1. Code sanity](#21-code-sanity)
  - [2.2. Code Credits](#22-code-credits)
  - [2.3. Thanks](#23-thanks)
  - [2.4. Features](#24-features)
    - [2.4.1. Features that where left out :](#241-features-that-where-left-out-)
    - [2.4.2. Additional Features compared to ircddbGateway:](#242-additional-features-compared-to-ircddbgateway)
- [3. Building and installing](#3-building-and-installing)
  - [3.1. Debian and Ubuntu packages](#31-debian-and-ubuntu-packages)
  - [3.2. Debian and Ubuntu from source](#32-debian-and-ubuntu-from-source)
  - [3.3. Standalone Alpine Linux](#33-standalone-alpine-linux)
  - [3.4. Pi-Star OS](#34-pi-star-os)
  - [3.5. Source builds](#35-source-builds)
    - [3.5.1. Source versions](#351-source-versions)
    - [3.5.2. Build options](#352-build-options)
  - [3.6. Running tests](#36-running-tests)
    - [3.6.1. Full test suite](#361-full-test-suite)
    - [3.6.2. MQTT schema tests](#362-mqtt-schema-tests)
  - [3.7. Configuring](#37-configuring)
    - [3.7.1. Dual stack](#371-dual-stack)
    - [3.7.2. Verify the running gateway](#372-verify-the-running-gateway)
    - [3.7.3. DTG group calls](#373-dtg-group-calls)
  - [3.8. Updating host files](#38-updating-host-files)
- [4. Dashboard](#4-dashboard)
- [5. Contributing](#5-contributing)
  - [5.1. Work Flow](#51-work-flow)
  - [5.2. Continuous Integration](#52-continuous-integration)
- [6. Used ports](#6-used-ports)
- [7. Version History](#7-version-history)
  - [7.1. Version 1.1](#71-version-11)
  - [7.2. Version 1.0](#72-version-10)
  - [7.3. Version 0.7](#73-version-07)
  - [7.4. Version 0.6](#74-version-06)
  - [7.5. Version 0.5](#75-version-05)
  - [7.6. Version 0.4](#76-version-04)
  - [7.7. Version 0.3](#77-version-03)
  - [7.8. Version 0.2](#78-version-02)
  - [7.9. Version 0.1](#79-version-01)
- [8. Future](#8-future)


# 1. Introduction
This is a port of G4KLX Jonathan Naylor's [ircddbGateway](https://github.com/g4klx/ircDDBGateway). It is wxWidgets free and has minimal dependencies to boost (header libs only) and libcurl. I plan to ad some features in the future

# 2. Current State
## 2.1. Code sanity
The current code is working, yet it is a mix of C and C++ of various ages and there is plenty of room for rework. I realised that G4KLx started programming this over a decade ago, when C++11 was not yet a thing !

The code has also been amended to no longer rely on compiler defines for paths like log or data. These can be set in configuration file.

Quite a few classes are more or less copy/paste from each other some sanitization by using base classes or template classes would greatly improve code maintainibility. Maybe one day ;)
## 2.2. Code Credits
- Jonathan Naylor G4KLX (The original author of [ircddbGateway](https://github.com/g4klx/ircDDBGateway))
- Thomas A. Early N7TAE (Code taken from his [smart-group](https://github.com/n7tae/smart-group-server) software)
- Geoffrey Merck F4FXL / KC3FRA [That's me !](https://github.com/F4FXL/)
## 2.3. Thanks
- Karel Kadlec for the [original Debian packaging proposal](https://github.com/F4FXL/DStarGateway/pull/72)
- Cyrille F1MHV / DF1CHB for the testing
- Jonathan Naylor G4KLX for all the work ahead and the rock solid code base
## 2.4. Features
All the features found in ircddbGateway are supposed to be working. Except the ones listed below

### 2.4.1. Features that where left out :
- CCS: is still being used? I always considered this as trojan horse to push some DMR Agenda into DStar and a burdain to use. Call sign routing is by far more flexible and superior.
- Starnet: You might consider running [Smart Group Server XL](https://github.com/F4FXL/smart-group-server-xl) from a dedicated computer instead.
- Announcement: same can be achieved using VoiceTransmit.
- APRSGateway capability: I would prefer to have some sort of TCP "APRS-IS proxy" program sitting between the program and the APRS server, thus keeping the ability to directly connect to APRS-IS or not, depending on the system owner wish. I run mostly DStar Only repeaters, having an additional program to maintain is unnecessary overkill.
- CallSign Server : this is a legacy from the dead project xreflector.net, I will most probably drop it for good.

### 2.4.2. Additional Features compared to ircddbGateway:
- Dual stack by default on repeaters and hotspots, with IPv6 preferred.
- ircDDB-assisted NAT traversal for G2, DExtra and DPlus. See [Used ports](#6-used-ports) for limitations.
- Forward RSMS1A app messages from/to  APRS-IS Network, yes you can send/receive messages to and from aprs. Yes, you can send messages to APRS stations and Vice Versa. Additionnally, part of the message is sent as Text Dat in the slow data. This allows you to read the message directly on your radio screen.
- Repeater Link status is sent to APRS-IS as a status frame
- Built-in download of hosts files

<a id="36-installing"></a>

# 3. Building and installing

Choose one installation method. Each guide includes the commands for that system.

| System | Installation method | Configuration file |
| --- | --- | --- |
| Debian Trixie or Forky, Ubuntu 24.04 or 26.04 LTS | [Install a .deb package](#31-debian-and-ubuntu-packages) | `/etc/dstargateway/dstargateway.cfg` |
| Debian or Ubuntu with systemd | [Build and install from source](#32-debian-and-ubuntu-from-source) | `/usr/local/etc/dstargateway.cfg` |
| Standalone Alpine Linux | [Install the gateway manually](#33-standalone-alpine-linux) | `/usr/local/etc/dstargateway.cfg` |
| Pi-Star OS with dstarclients | [Replace the existing gateway](#34-pi-star-os) | `/etc/dstarclients/DStarGateway.ini` |

<a id="31-debian-packages"></a>
## 3.1. Debian and Ubuntu packages

Download packages from [GitHub Releases](https://github.com/F4FXL/DStarGateway/releases/).
For the latest validated build of `develop`, look for **DStarGateway – Development Build**.
[Choose a package](docs/Debian.md#choosing-a-package) for your distribution and release.
Match the architecture reported by `dpkg --print-architecture` (`amd64`, `arm64` or `armhf`).

Follow the [installation and first start guide](docs/Debian.md#installation-and-first-start).
Both services are disabled on first installation. The package includes GPSD
and MQTT support, with MQTT disabled in the supplied configuration.
See the [package guide](docs/Debian.md) for upgrades and local package builds.

<a id="311-debian-and-ubuntu"></a>
<a id="361-debian-and-ubuntu-with-systemd"></a>

## 3.2. Debian and Ubuntu from source

Use this method for a manual installation with systemd. The commands below
build the development branch. For a stable release, follow the
[release instructions](#351-source-versions) after cloning.

**Install the dependencies**

```sh
sudo apt update
sudo apt install git build-essential libcurl4-openssl-dev libboost-dev nlohmann-json3-dev
sudo apt install bash bind9-host wget
```

The [gateway unit](debian/dstargateway.service) uses Bash and `host` to wait
for DNS resolution of `google.com`. The optional `newhostfiles` target uses `wget`.

Install only the optional libraries you need.

```sh
sudo apt install libgps-dev        # GPSD
sudo apt install libmosquitto-dev  # MQTT
```

Use the same [build options](#352-build-options) for `make` and `sudo make install`.

**Build as your regular user**

```sh
git clone --branch develop https://github.com/F4FXL/DStarGateway.git
cd DStarGateway
make
./DStarGateway/dstargateway --version
```

**Install and start**

Back up the configuration and local host files before upgrading.

```sh
sudo make install
```

The installer creates the `dstar` account, installs the binaries under
`/usr/local/bin` and copies data to `/usr/local/share/dstargateway.d/`.
It enables both `dstargateway.service` and `dgwtimeserver.service` at boot.
If you do not use the time server, disable it with
`sudo systemctl disable dgwtimeserver.service`.

To download fresh host files immediately, run `sudo make newhostfiles`.
[Configure the gateway](#37-configuring) before starting it.

```sh
sudo systemctl restart dstargateway.service
sudo systemctl status dstargateway.service
```

<a id="312-alpine-linux-and-pi-star-os"></a>
<a id="362-alpine-linux"></a>

## 3.3. Standalone Alpine Linux

For an existing hotspot running Pi-Star OS, use the [Pi-Star instructions](#34-pi-star-os).
The top-level `make install` target calls `systemctl`. On Alpine with OpenRC,
install the gateway manually.

**Install the dependencies as root**

```sh
sudo apk add git ca-certificates build-base linux-headers curl-dev boost-dev nlohmann-json coreutils
```

Install only the optional libraries you need and select the corresponding
[build options](#352-build-options).

```sh
sudo apk add gpsd-dev       # GPSD
sudo apk add mosquitto-dev  # MQTT
```

**Build as your regular user**

The example uses `develop`. For a stable release, follow the
[release instructions](#351-source-versions) after cloning.

```sh
git clone --branch develop https://github.com/F4FXL/DStarGateway.git
cd DStarGateway
make DStarGateway/dstargateway
./DStarGateway/dstargateway --version
```

**Install and start, if you are a Pi-Star OS user, skip to next chapter !**

For a fresh installation, run the following as root from the repository root.
The example uses a dedicated account and the default paths.

```sh
addgroup -S dstar
adduser -S -D -H -G dstar dstar
mkdir -p /usr/local/bin /usr/local/etc /var/log/dstargateway
mkdir -p /usr/local/share/dstargateway.d/hostsfiles.d
install -m 755 DStarGateway/dstargateway /usr/local/bin/dstargateway
install -m 640 -o root -g dstar DStarGateway/example.cfg /usr/local/etc/dstargateway.cfg
cp Data/*.ambe Data/*.indx Data/*_Hosts.txt /usr/local/share/dstargateway.d/
chown -R dstar:dstar /usr/local/share/dstargateway.d /var/log/dstargateway
```

[Edit the configuration](#37-configuring), then run the gateway as `dstar`
to check it in the foreground.

```sh
su -s /bin/sh -c '/usr/local/bin/dstargateway /usr/local/etc/dstargateway.cfg' dstar
```

This installs the gateway only. The repository does not supply an OpenRC
service script. For upgrades, stop the gateway and replace only the binary
to preserve your configuration and host files.

<a id="363-pi-star-os"></a>

## 3.4. Pi-Star OS

These steps target **Pi-Star OS on Alpine Linux** with the existing
[dstarclients package](https://github.com/MW0MWZ/MMDVM_APK/tree/main/packages/community/dstarclients).
Check that Pi-Star uses
`/usr/bin/dstargateway`, `/etc/dstarclients/DStarGateway.ini` and
`Data=/usr/share/dstarclients/` under `[Paths]`. For a custom layout or a
legacy Raspberry Pi OS image, skip this target.

1. Install the build dependencies and get the source. If you already have
   a checkout containing this target, skip the clone and enter that directory.

   ```sh
   sudo apk add git ca-certificates build-base linux-headers curl-dev boost-dev nlohmann-json mosquitto-dev gpsd-dev
   git clone --branch develop https://github.com/F4FXL/DStarGateway.git
   cd DStarGateway
   ```

2. Build just the gateway as your regular user. Keep MQTT for the dashboard
   and GPSD for mobile operation. On boards with little RAM, build without
   parallel jobs.

   ```sh
   make clean
   make USE_MQTT=1 USE_GPSD=1 DStarGateway/dstargateway
   ./DStarGateway/dstargateway --version
   ```

3. If your internet provider gives you IPV6 connectivity, check that the hotspot has a global IPv6 address, a working IPv6 route
   and DNS resolution for `ircv6.openquad.net`. Dual mode and IPv6 preference
   are the defaults. If overridden, review `IPMode` and `PreferIPv6` under
   `[General]`. The installer requires dual mode and keeps your preference.

   ```sh
   ip -6 addr show scope global
   ip -6 route show default
   nslookup ircv6.openquad.net
   ```

4. Wait for radio traffic to stop, then install. Do not edit the dashboard
   configuration during the upgrade.

   ```sh
   sudo make install-pistar
   ```

   The target backs up the binary and configuration
   under `/root/dstargateway.XXXXXX`. Save the printed directory name.
   It enables an existing `ircv6.openquad.net` entry or uses a disabled
   empty section or missing slot among the four ircDDB networks. Keep
   `ircv4.openquad.net` enabled for IPv4. If all slots are occupied, choose
   one manually before retrying. Blank credentials use the gateway callsign
   and an empty password.

   The installer sets `FileLevel=none` in `[Log]` to disable file logging,
   including `Headers.log` and `Links.log`. It leaves the console and MQTT
   levels unchanged. No gateway log directory is required.

  The installer updates the configuration, then
   atomically replaces the executable. If installation fails, it attempts
   to restore the previous files. Pi-Star keeps its own voice announcements, time
   announcements and host files.

   **APRS <=> RSMS1A messaging** requires an APRS-IS passcode. The installer keeps
   existing settings in `[APRS]` and respects `Enabled=0`. If the passcode
   is missing, it checks `/etc/aprsclients/APRSGateway.ini` for the same
   base callsign. It copies `Server`, `Port` and `Password` from `[APRS-IS]`
   into missing `Hostname`, `Port` and `Password` settings in `DStarGateway.ini`.
   This is a one-time copy. Later dashboard changes are not synchronized.

   If no usable passcode is available, including the template value `9999`,
   the installer prompts without echoing your input. Press Enter to skip
   APRS messaging. Without a terminal, installation continues with a warning.
   The default server is `rotate.aprs2.net` on TCP port `14580`. The passcode
   is stored in plain text in `DStarGateway.ini`. Redact it before sharing
   the configuration.

1. Restart Pi-Star MCP when the hotspot is idle to load the new binary.
   The installer leaves the running gateway alone. MCP also manages
   MMDVM-Host and Mosquitto, so the restart may briefly interrupt them.

   ```sh
   sudo rc-service pistar-mcp restart
   ```

   Pi-Star MCP launches the gateway directly. Starting the separate
   `dstargateway` service could launch a second instance.

   Check the version, dashboard, voice announcements and MQTT logs.
   Look for separate IPv4 and IPv6 `TCP connected to` messages on the two
   QuadNet networks. Verify registration and make a G2 call in each direction.
   Allow outbound TCP 9007 and check UDP 9011 for IPv6 G2 and UDP 40000
   for IPv4 G2. A running service alone does not confirm connectivity.

   ```sh
   /usr/bin/dstargateway --version
   ps -o pid,ppid,user,args | grep -E '[p]istar-mcp|[d]stargateway'
   netstat -tn | grep ':9007'
   ```

   Recheck after a dashboard configuration change or a Pi-Star update.
   Package upgrades can replace the binary.

<a id="31-prerequisites-and-dependencies"></a>
<a id="35-building-and-testing"></a>

## 3.5. Source builds

| Purpose | Requirements | When needed |
| --- | --- | --- |
| Get and build the source | Git, GNU Make and g++ with C++17 support | All builds from Git |
| Networking | Boost 1.69 or newer for header-only Asio and System | All builds |
| Download host files | libcurl | All builds |
| Read JSON host files | nlohmann/json | All builds |
| Read positions from GPSD | libgps | `USE_GPSD=1` |
| Connect to an MQTT broker | libmosquitto | `USE_MQTT=1` |

<a id="32-getting-the-source-code"></a>
<a id="33-selecting-the-source-code-version"></a>

### 3.5.1. Source versions

Choose one version after cloning. Run the commands from the repository
root as your regular user. Save local changes before switching versions. Run `make clean` before
rebuilding an existing checkout.

**Stable release (recommended for regular use)**

```sh
git fetch --tags
latestTag=$(git tag --list 'v[0-9]*' --sort=-version:refname | grep -E '^v[0-9]+([.][0-9]+)+$' | head -n 1)
git checkout --detach "$latestTag"
```

This selects the highest numbered release tag. Follow the README from that
tag. Older releases may have different dependencies and build options.
In particular, v1.0 predates MQTT support.

**Update an existing development checkout**

```sh
git checkout develop
git pull --ff-only origin develop
```

<a id="34-build-options"></a>
<a id="351-building"></a>

### 3.5.2. Build options

| Make variable | Default | Set to 1 to enable |
| --- | --- | --- |
| `USE_GPSD` | Off | GPSD position updates |
| `USE_MQTT` | Off | MQTT support |
| `ENABLE_DEBUG` | Off | Debug symbols, assertions and stack traces using libdl and addr2line |

<a id="3503-build-with-mqtt-support"></a>

MQTT builds connect to the broker by default, even without an `[MQTT]`
section. Set `enabled=false` in `[MQTT]` to disable the connection. See the
[MQTT guide](docs/MQTT.md) for configuration, topics and message examples.

Choose one command. Each builds the gateway and the DGW utilities.

```sh
make                                      # Default release
make USE_GPSD=1                           # GPSD
make USE_MQTT=1                           # MQTT
make USE_GPSD=1 USE_MQTT=1                # Both features
make ENABLE_DEBUG=1 USE_GPSD=1 USE_MQTT=1 # Debug with both features
```

Run `make clean` before changing build options. Make does not automatically
recompile every object when compiler flags change. Use the same options for
the build, tests and installation.

Check the binary you just built, even if an older version is installed.

```sh
./DStarGateway/dstargateway --version
```

The banner shows which features were compiled in. It does not check whether
GPSD or the MQTT broker is running.

<a id="352-running-tests"></a>

## 3.6. Running tests

Run tests from the repository root. The following dependencies are only
needed for testing.

| Test dependencies | Debian and Ubuntu | Alpine Linux |
| --- | --- | --- |
| GoogleTest and GoogleMock | `sudo apt install libgtest-dev libgmock-dev` | `sudo apk add gtest-dev` |
| Python 3 and jsonschema 4 or later | `sudo apt install python3-jsonschema` | `sudo apk add py3-jsonschema` |

### 3.6.1. Full test suite

Use the same options as for the build. Choose one command.

```sh
make run-tests
make USE_GPSD=1 USE_MQTT=1 run-tests
```

With `USE_MQTT=1`, the suite also runs the MQTT schema and event tests.
Set up the Python dependencies below before running the suite.

### 3.6.2. MQTT schema tests

To validate the schema and JSON examples without compiling C++ or running
a broker, install the Python package above and run `make test-mqtt-schema`.

**Virtual environment for older distributions**

If your distribution ships jsonschema 3.x, use Python 3.8 or later in a
virtual environment for JSON Schema Draft 2020-12. On Debian or Ubuntu,
including Ubuntu 20.04, run the following from the repository root.

```sh
sudo apt install python3-venv
python3 -m venv "$HOME/mqtt-tests"
. "$HOME/mqtt-tests/bin/activate"
python -m pip install 'jsonschema==4.23.0'
make test-mqtt-schema
```

In a new shell, run `. "$HOME/mqtt-tests/bin/activate"` before the MQTT
tests. See the [MQTT testing guide](docs/MQTT.md#15-testing) for the
event tests.

## 3.7. Configuring

Edit the [configuration file for your installation](#3-building-and-installing).
The [example configuration](DStarGateway/example.cfg) lists the available settings.
Keep your callsign, repeater and network settings when upgrading. Installation
preserves an existing configuration file, so new options may be missing.

Section names and keys are case insensitive. Use `true`, `false`, `1` or `0`
for booleans and a decimal point for floating-point values.

Use either `[Gateway]` or the Pi-Star alias `[General]` for gateway and network
settings. Both names accept the same keys. Specify exactly one of these sections.

For each number from 1 to 4, use either `[Repeater_1]` or `[Repeater 1]`,
and either `[ircddb_1]` or `[IRCDDB 1]`, replacing `1` with that number.
You can mix styles across numbers. Giving both names for the same repeater
or network is an error, even if a section is empty or disabled.

Use `type=dummy` to run a module without a physical repeater. Dummy modules
share a handler that logs outgoing data without opening a repeater UDP socket.
An empty `address` defaults to `127.0.0.1`. An explicit IPv4 or IPv6 address
is independent of the Homebrew and Icom bindings. The port still applies
to D-RATS when enabled.

### 3.7.1. Dual stack

Dstargateway uses both IP families and prefers IPv6 by default.
Each setting in `[Gateway]` / `[General]` overrides its own default.

**Upgrading an existing gateway.** If `ipMode` is missing, the gateway now
also listens on IPv6 where available. An existing `address` or `address4`
binding applies only to IPv4. Check your IPv6 bindings and firewall rules
before restarting. Set `ipMode=ipv4` to keep IPv4 only. If your file already
specifies `ipMode=ipv4`, change it to `dual` to enable IPv6.

| Setting | Default | Effect |
| --- | --- | --- |
| `ipMode` | `dual` | Enable IPv4 and IPv6. The gateway rejects IPv6-only startup. |
| `address4` | Legacy `address`, then `0.0.0.0` | A non-empty IPv4 address overrides the legacy binding. |
| `address6` | `::` | Listen on all local IPv6 addresses or specify one local IPv6 address without brackets or a prefix length. |
| `preferIPv6` | `true` | Set to `false` to prefer IPv4 in dual mode. The preference cannot enable a disabled family. |

The cache keeps one address per family for each remote gateway. For new G2 streams
and DCS/DExtra/DPLus reflector links, the gateway checks the local IPv6 route and can fall
back to IPv4 when the peer has an IPv4 address. A local route does not
guarantee that the peer will reply. Linking checks the IPV6 route on each retry.
An active IPv4 link stays on IPv4 when IPv6 returns.

Homebrew and Icom use their own local bindings (`hbAddress` and `icomAddress`).
Keep each Homebrew or Icom repeater address in the same family as its controller binding.
Local IPv4 repeaters can continue to use IPv4 while the gateway runs in dual mode.

Each enabled ircDDB section opens a separate TCP connection. To use both
QuadNet networks, edit two of the available sections, keeping your credentials.
An IPv4-only hostname will still resolve to IPv4 with `preferIPv6=true`.

```ini
[ircddb_1]
enabled=true
hostname=ircv4.openquad.net

[ircddb_2]
enabled=true
hostname=ircv6.openquad.net
```

The gateway keeps one IPv4 and one IPv6 address per gateway callsign.
An explicit ircDDB lookup can combine replies from independent networks
when they describe the same route. A negative reply from one network
does not discard a valid reply from another. G2 and reflector links choose
an address when routing, using the families available on their own sockets.
For example, G2 can use IPv6 while DExtra falls back to IPv4.

### 3.7.2. Verify the running gateway

On systemd, restart the service when the gateway is idle. Check local listeners and
outgoing ircDDB connections separately.

```sh
sudo systemctl restart dstargateway.service
sudo ss -lunp | grep dstargateway
sudo ss -tnp | grep dstargateway
```

With wildcard bindings, look for `0.0.0.0:40000` and `[::]:9011` for G2 voice.
An established ircDDB connection uses remote TCP port 9007.
If only IPv4 appears, check the configuration path in `systemctl cat dstargateway.service`
and look for `Gateway.ipMode=dual` or `keeping IPv4 only` in the gateway log.

If the log reports `IRCClient: no usable address`, check the configured mode
and local name resolution, for example with `getent ahostsv6 ircv6.openquad.net`.
The warning occurs before the TCP connection attempt.

To check the family used during a G2 call, capture traffic on both ports.

```sh
sudo tcpdump -ni any 'udp port 40000 or udp port 9011'
```

### 3.7.3. DTG group calls

**Individual calls are currently not supported, still on the roadmap [#88](https://github.com/F4FXL/DStarGateway/issues/88).**

Each configured DV module can send and receive group calls through its DTG v1
server. The module also plays voice announcements and echo replies sent by
the server. The network access lists in `[AccessControl]` apply to incoming
DTG audio, including service replies. When using a whitelist, include the
callsigns used by the server for these replies.

The gateway opens an outbound UDP session from an ephemeral port per module.
It uses the gateway's address bindings and IP preference, and resolves the
server again on reconnect. A silent server triggers a new login after 30 seconds.
Check the log for registration, password or version errors. These refusals
stop retries until the gateway restarts.

DTG is disabled by default. Configure up to four networks using `[DTG_1]` to
`[DTG_4]` (or `[DTG 1]` to `[DTG 4]`). Each enabled network needs a unique
name of 1–7 characters, a hostname or IP address and a password. The default
UDP port is 30071. Set `dtg` in an existing repeater section to the number of
a configured network, or use `0` to disable DTG on that module.
If the selected network is disabled, the module starts without DTG and
keeps its reflector settings. You can re-enable the network without editing
the repeater section. A reference to a missing section remains an error.

```ini
[DTG_1]
enabled=true
name=HAMTHNG
address=dtg.example.net
port=30071
password=replace-me

[Repeater_1]
# Keep the other repeater settings.
dtg=1
```

**Keep the talkgroup number in URCALL for every over.** For example, on
F5ZEE-C set RPT1 to `F5ZEE  C`, RPT2 to `F5ZEE  G` and URCALL to `208`.
Use digits only, with spaces allowed on either side. Selecting a talkgroup
keeps the reflector connected. Switch back to `CQCQCQ` to use it again.

The gateway selects the route at the start of each transmission. If the
session is down, wait for login and press PTT again. Restricted callers
cannot transmit to DTG. Group calls never fall back to G2 or to a reflector
and are kept off incoming reflector and dongle links.

| URCALL | Destination or action |
| --- | --- |
| Numeric talkgroup | Send to the configured DTG server |
| `4000` | Clear dynamic talkgroups and keep static subscriptions |
| `4010` / `4011` | Announce static / dynamic talkgroups |
| `9990` | Network echo test |
| `CQCQCQ` | Use the current reflector link, if any |
| `U` in position 8 | Unlink the reflector |
| `E` in position 8 | Local echo test, if enabled |
| Station callsign | G2 callsign routing via ircDDB |

The numeric service codes above follow [HamThings](https://hamthings.it/wiki.html).
The server manages subscriptions. Individual calls by callsign
continue to use G2 via ircDDB.

Local RF takes priority. DTG audio stays off reflector and dongle links.
The gateway leaves overlapping network transmissions to the repeater
controller, just as it does for G2 and reflectors.

Every DTG voice packet carries a full header. If the first packets are lost
or the module becomes available during a call, reception can start with the
next voice frame. After two seconds without a frame, the gateway ends the
DTG transmission on the repeater.

## 3.8. Updating host files

Keep each protocol's `hostfileUrl` for TXT files. To download the shared
Pi-Star JSON file as well, add the following setting to `[HostsFiles]`.

```ini
[HostsFiles]
jsonHostfileUrl=https://www.pistar.uk/downloads/DStar_Hosts.json
```

Use either `[HostsFiles]` or `[Hosts Files]`. Both sections accept
`HostsFiles` as an alias for `downloadedHostsFiles` and either `ReloadTime`
or `ReloadTimer` as an alias for `downloadTimer`. Use only one name per
setting, even if a value is empty. The gateway rejects conflicting names.

Both formats use `downloadTimer` in hours (minimum 24, default 72).
After the initial load, periodic refreshes run in the background. Send
`SIGUSR1` to request a refresh without changing the schedule. Requests
received during a refresh trigger a single follow-up refresh.

If another tool manages `DStar_Hosts.json`, leave `jsonHostfileUrl`
empty or omit it to disable downloads by DStarGateway. At startup and on
each refresh, DStarGateway reads the file in `downloadedHostsFiles` if present,
even when the URL is empty or the download fails. It then applies local
overrides from `customHostsfiles`.

**How addresses are combined**

1. Within each directory, start with the TXT files. For the same callsign
   and protocol, a usable JSON address replaces only its own IP family.
   An IPv4-only JSON entry keeps the IPv6 address from TXT.
2. Apply the same rule to the custom directory. A valid custom definition
   replaces the entire unlocked downloaded entry. To keep both families,
   supply both in the custom directory.
3. A locked row stands alone and blocks later overrides. In TXT, any third
   field locks the row, including an inline `#`. Put comments on separate
   lines starting with `#`. In JSON, use `"locked": true`. The lock applies
   even if the gateway cannot use that IP family.

For example, these two custom files give DCS208 both addresses.

`DCS_Hosts.txt`

```text
DCS208 192.0.2.208
```

`DStar_Hosts.json`

```json
{
  "reflectors": [
    {"name": "DCS208", "reflector_type": "DCS", "ipv6": "2001:db8::208"}
  ]
}
```

Without the custom JSON entry, DCS208 uses only `192.0.2.208`, even if
the downloaded files list an IPv6 address. Replace these example addresses
with the actual endpoints.

Use `REF` for DPlus, `XRF` for DExtra and `DCS` for DCS and XLX. Entries
of type `DCS` with an `XLX` prefix follow the XLX enable setting.
Changing protocol replaces both addresses. Each JSON entry can provide
`ipv4`, `ipv6` or both. Use literals without brackets or hostnames.
The gateway looks up only A records for `ipv4` and AAAA records for `ipv6`.
A TXT hostname can supply both families.

If you used `make install` with the default paths on a systemd host, you can
also refresh the standard Pi-Star TXT files from the source directory
when the gateway is idle.

```sh
sudo make newhostfiles
sudo systemctl restart dstargateway.service
```

For a missing XRF entry, the ircDDB client can look up a name such as
`XRF208.reflector.ircddb.net` for DExtra. REF, DCS and XLX use host files
without this DNS fallback.

# 4. Dashboard
@johnhays K7VE (SK) has developed a nice lightweight NodeJS dashboard. Code and instructions can be found on his [GitHub](https://github.com/johnhays/dsgwdashboard). 

Here is an instances of it maintained by @richark :
- [https://n7jn.sjcars.org/](https://n7jn.sjcars.org/)


# 5. Contributing
## 5.1. Work Flow
I Use [Git flow](https://danielkummer.github.io/git-flow-cheatsheet/) as my workflow. PR are welcome but pleasee observe following rules :
- You have tested your code thoroughly
- Compilation produces no warnings
- Code formating rules are observed (these are very lousy though)

## 5.2. Continuous Integration

[CircleCI](https://app.circleci.com/pipelines/github/F4FXL/DStarGateway?filter=all)
automatically builds and tests DStarGateway on Ubuntu and Alpine Linux
with all combinations of GPSD and MQTT support, in both debug and release modes.

Debian and Ubuntu packages are also built and tested on all supported
architectures. Each package undergoes installation, upgrade, removal
and purge tests before publication.

See the [package guide](docs/Debian.md) and
[CI configuration](.circleci/config.yml) for details.

# 6. Used ports

| Service | Transport | IPv4 | IPv6 |
| --- | --- | --- | --- |
| DPlus | UDP | 20001 | 20001 |
| DExtra | UDP | 30001 | 30001 |
| DCS / XLX over DCS | UDP | 30051 | 30051 |
| G2 voice | UDP | 40000 | 9011 |
| DTG (outgoing) | UDP | 30071 | 30071 |
| ircDDB (outgoing) | TCP | 9007 | 9007 |
| APRS-IS (outgoing) | TCP | 14580 by default | 14580 by default |

These are the standard ports. Reflector pools can allocate additional local
ports. G2 uses UDP 9011 on IPv6 for QuadNet compatibility, including on `::1`.
When a peer uses a translated UDP source port, G2 can reply to the learned port.

For incoming calls, allow the required UDP traffic on each family in use.
ircDDB can ask the destination to send an outbound probe. The first header
may arrive before the probe opens a path through a stateful firewall or NAT.
A second PTT may be needed. Successful local binding alone does not establish
external reachability.

With `address6=::`, DStarGateway asks the OS to prefer a non-temporary
IPv6 source for ircDDB TCP connections and for G2, DTG, DExtra and DPlus UDP
sockets, including outgoing links. This reduces the risk of a peer sending
its NAT Traversal probe to an old temporary address after the local address rotates.
It applies even when `preferIPv6=false` and does not change system settings.

The preference uses [RFC 5014](https://datatracker.ietf.org/doc/html/rfc5014)
where supported. Otherwise the OS keeps its default policy. Different routes
or prefixes can still select different sources. To use a specific address,
set `address6` to a non-temporary local IPv6 address and restart the gateway.
This also restricts other services using that setting. Update it if your
provider changes the prefix.

RemoteControl is disabled by default. `[Remote]` (alias `[Remote Commands]`)
controls both UDP and MQTT. A blank password disables UDP only. **If Remote is
enabled, upgrading to an MQTT build enables [MQTT commands](docs/MQTT.md#16-remote-commands)
unless you explicitly disable MQTT.**
Restrict publish access to `<name>/command` on the broker before upgrading.
[DGWRemoteControl](DGWRemoteControl/README.md) has its own address preference.
[DGWTimeServer](DGWTimeServer/README.md) selects the G2 port from the destination.
[DGWVoiceTransmit and DGWTextTransmit](DGWVoiceTransmit/README.md) always send to
`127.0.0.1:40000`. If you bind G2 to a single non-loopback IPv4 address, these
local tools cannot reach that socket.

# 7. Version History
## 7.1. Version 1.1
- [**Improvement**] Speed up DNS lookup. Thankx @LX1IQ ([#95](https://github.com/F4FXL/DStarGateway/pull/95))
- [**Bugfix**] D-Plus unlinking via MQTT command  `mosquitto_pub -h localhost -q 2 -t 'dstar-gateway/command' -m 'Unlink F4FXL__B D-Plus REF208_T'` does not trigger vocal annoucement. Thanks @LX1IQ ([#94](https://github.com/F4FXL/DStarGateway/pull/94))
- [**Improvement**] Add easy PiStar OS drop in installer ([#90](https://github.com/F4FXL/DStarGateway/issues/90))
- [**Improvement**] Add [DTG group calls](#373-dtg-group-calls) on the HamThings network. ([#85](https://github.com/F4FXL/DStarGateway/issues/85))
- [**Improvement**] Harden network parsing. Malformed packets will no longer crash the gateway easily. Thanks to @MW0MWZ ([#86](https://github.com/F4FXL/DStarGateway/issues/86))
- [**Improvement**] Add MQTT support! DStargateway can now be used as a drop in replacement inside PiStar, providing all added functionality like messaging, seamless NAT Traversal, dual stack. ([#78](https://github.com/F4FXL/DStarGateway/issues/78))
- [**Improvement**] Restore dummy repeater support ([#83](https://github.com/F4FXL/DStarGateway/issues/83))
- [**Improvement**] DstarGateway is now able to start by reading a PiStar configuration file. Yet, it keeps its own APRS configuration to preserve messaging. The ```Voice``` option is ignored for now. ([#80](https://github.com/F4FXL/DStarGateway/issues/80))
- [**Bugfix**] Host files not periodically refreshed ([#82](https://github.com/F4FXL/DStarGateway/issues/82))
- [**Bugfix**] Fix Host file download silently failing and not cleaning temporary files ([#79](https://github.com/F4FXL/DStarGateway/issues/79))
- [**Improvement**] Add support for PiStar JSON host file ([#77](https://github.com/F4FXL/DStarGateway/issues/77))
- [**Improvement**] Improve ircDDB logging ([#76](https://github.com/F4FXL/DStarGateway/issues/76))
- [**Improvement**] Add optional IPv4/IPv6 dual stack ([#35](https://github.com/F4FXL/DStarGateway/issues/35))
- [**Bugfix**] Keep cache updates active when ircDDB logging is disabled ([#75](https://github.com/F4FXL/DStarGateway/issues/75))
- [**Bugfix**] Fix a crash on malformed NAT traversal IRC messages, thanks @V-i-x-x ([#74](https://github.com/F4FXL/DStarGateway/pull/74))
## 7.2. Version 1.0
- [**Improvement**] Add portugues audio files, thanks @PY4Ei ([#73](https://github.com/F4FXL/DStarGateway/issues/73))
- [**Bugfix**] Fix crash on empty RS-MS1A sender field, thanks @ewpratten ([#71](https://github.com/F4FXL/DStarGateway/pull/71))
- [**Bugfix**] Fix duplicate G2 routes ([#64](https://github.com/F4FXL/DStarGateway/issues/64))
- [**Bugfix**] Fix decoding of DTMF commands with leading 0 ([#61](https://github.com/F4FXL/DStarGateway/issues/61))
- [**Improvement**] Add second French voice ([#60](https://github.com/F4FXL/DStarGateway/issues/60))
- [**Improvement**] Clarify French "Linking to" announcement ([#60](https://github.com/F4FXL/DStarGateway/issues/60))
- [**Bugfix**] Fix program stops responding and uses 100% cpu when cross banding using gateway call or callsign routing ([#62](https://github.com/F4FXL/DStarGateway/issues/62))
- [**Improvement**] Improve threading handling ([#58](https://github.com/F4FXL/DStarGateway/issues/58))
- [**Improvement**] Add Add an option to disable logging of ircddb traffic ([#59](https://github.com/F4FXL/DStarGateway/issues/59))
- [**Bugfix**] Fix repeater not reverting to startup reflector after issueing a command through remote control. ([#57](https://github.com/F4FXL/DStarGateway/issues/57))
- [**Bugfix**] Fix corrupted slow data leading to DV Text Message not being sent to ircddb. Thanks to Manfred DL1JM for all the testing. ([#55](https://github.com/F4FXL/DStarGateway/issues/55))
- [**Improvement**] Add version info to output of --version ([#56](https://github.com/F4FXL/DStarGateway/issues/56))
- [**Improvement**] Automatically download hosts files on startup. It is also possible to specify custom hosts files to override hosts from the internet. Needs some configuration adjustement, see example.cfg. ([#50](https://github.com/F4FXL/DStarGateway/issues/50))
- [**Improvement**] Limit log reporting ([#44](https://github.com/F4FXL/DStarGateway/issues/44))
- [**Improvement**] Improve CI to include all variants of build configurations ([#40](https://github.com/F4FXL/DStarGateway/issues/40))
- [**Bugfix**] Fix #43 Cache not updated when answering ircddb gateway is only connected to one network ([#43](https://github.com/F4FXL/DStarGateway/issues/43))
- [**Bugfix**] Fix #37 Unable to transmit multiple files (DGWVoiceTransmit) ([#37](https://github.com/F4FXL/DStarGateway/issues/37))
- [**Bugfix**] Fix #36 Error1 Build fails in some environment ([#36](https://github.com/F4FXL/DStarGateway/issues/36))
- [**Bugfix**] Fix #38 g++ 13 build ([#38](https://github.com/F4FXL/DStarGateway/issues/38))
- [**Bugfix**] Add support for libgps API version greater than 10([#39](https://github.com/F4FXL/DStarGateway/issues/39))
- [**Bugfix**] Fix Dongles requires a Frequency ([#15](https://github.com/F4FXL/DStarGateway/issues/15))
## 7.3. Version 0.7
- [**Bugfix**] Unknow repeater entries in log when using Icom Hardware ([#34](https://github.com/F4FXL/DStarGateway/issues/34))
- [**Bugfix**] Malformed callsign in some cases when using DV-G (NMEA) ([#33](https://github.com/F4FXL/DStarGateway/issues/33))
- [**Bugfix**] Crash on startup with Icom Hardware. Thanks to Josh AB9FT for reporting the issue.([#31](https://github.com/F4FXL/DStarGateway/issues/31))
- [**Improvement**] Add/Fix DPRS Object support([#28](https://github.com/F4FXL/DStarGateway/issues/28))
- [**Improvement**] Log incoming DPRS frames so they can be used in e.g. dashboards([#29](https://github.com/F4FXL/DStarGateway/issues/29))
## 7.4. Version 0.6
- [**Improvement**] Add DRats Support ([#24](https://github.com/F4FXL/DStarGateway/issues/24))
- [**Improvement**] Add call sign lists ([#22](https://github.com/F4FXL/DStarGateway/issues/22))
- [**Improvement**] Add a way to override Slow Data in VoiceTransmit ([#23](https://github.com/F4FXL/DStarGateway/issues/23))
- [**Improvement**] Add time server
- [**Improvement**] Gracefully exit on SIGINT and SIGTERM ([#21](https://github.com/F4FXL/DStarGateway/issues/21)). DStarGateway can also be run as a "forking" daemon. This might be required for distros still using sysv. Systemd can live without it.
- [**Improvement**] Add text transmit utility dgwtexttransmit ([#18](https://github.com/F4FXL/DStarGateway/issues/18))
- [**Improvement**] Add voice transmit utility dgwvoicetransmit ([#18](https://github.com/F4FXL/DStarGateway/issues/18))
## 7.5. Version 0.5
- [**Improvement**] Add remote control utility dgwremotecontrol ([#17](https://github.com/F4FXL/DStarGateway/issues/17))
- [**Bugfix**] Two simultaneous incoming G2 streams would fail to be transmitted on dual band repeaters ([#16](https://github.com/F4FXL/DStarGateway/issues/16))
- [**Improvement**] Add NAT Traversal for G2 and DExtra, using IRCDDB as a Rendez Vous server ([#5](https://github.com/F4FXL/DStarGateway/issues/5))
- [**Improvement**] Add forwarding of RS-MS1A messages to APRS-IS ([#9](https://github.com/F4FXL/DStarGateway/issues/9))
- [**Bugfix**] Failed to download XLX Hosts when URL contains a = sign ([#14](https://github.com/F4FXL/DStarGateway/issues/14))
- [**Bugfix**] Remote control connection failed ([#13](https://github.com/F4FXL/DStarGateway/issues/13))
- [**Bugfix**] Trying to connect to ghost ircDDB when no ircDDB is configured
## 7.6. Version 0.4
- [**Improvement**] Add APRS status link feature ([#8](https://github.com/F4FXL/DStarGateway/issues/8))
- [**Bugfix**] Positions received over radio were not sent to APRS-IS when GPDS connection failed. ([#7](https://github.com/F4FXL/DStarGateway/issues/7))
- [**Improvement**] Bring back GPSD support ([#6](https://github.com/F4FXL/DStarGateway/issues/6))
- [**Improvement**] Log enhancements ([#4](https://github.com/F4FXL/DStarGateway/issues/4))
## 7.7. Version 0.3
- [**Improvement**] Get rid of libconfig++ dependency. When upgrading from earlier version you need to manualy delete the config file before reinstalling.
## 7.8. Version 0.2
- [**Bugfix**] ircDDBFreeze when repeater not found ([#1](https://github.com/F4FXL/DStarGateway/issues/1))
- Code sanitization
## 7.9. Version 0.1
First working version
# 8. Future
I started this during my 2021 seasons holiday. It took me almost 8 days to get to a workable version. Here are a couple of stuff I'd like to do :
- &#9745; ircDDB-assisted NAT traversal for G2, DExtra and DPlus
- &#9745; Send the connection status to APRS-IS as a status frame
- &#9745; Reinstantiate DRATS
- &#9745; Migrate all the "accessories" (VoiceTransmit, RemoteControl ...)
- &#9745; Automatic refresh of host files
- &#9746; Reduce ircDDB dependency, build something more P2P, maybe based on [Distributed Hashtable](https://github.com/DavidKeller/kademlia) ?
- &#9745; Forward messages from RS-MS1A to APRS and vice versa
- Everything that might come handy to make dstar the most powerful system ever :)
