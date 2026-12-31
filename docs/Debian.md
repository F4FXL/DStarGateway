# DStarGateway on Debian

## Choosing a package

Check your Debian release and architecture on the target machine.

```sh
grep '^VERSION_CODENAME=' /etc/os-release
dpkg --print-architecture
```

On [GitHub Releases](https://github.com/F4FXL/DStarGateway/releases/),
choose a numbered release for regular use. To test changes from `develop`,
choose **DStarGateway – Development Build**. CircleCI updates this prerelease
after the current commit on `develop` passes all checks.
Under **Assets**, look for `dstargateway_<version>_<codename>_<architecture>.deb`.
Older releases may only offer source code.

Select the package matching your Debian release and the architecture reported by `dpkg --print-architecture`.

| Debian release | 64-bit x86 | 64-bit ARM | 32-bit ARM hard-float |
| --- | --- | --- | --- |
| Trixie | `_trixie_amd64.deb` | `_trixie_arm64.deb` | `_trixie_armhf.deb` |
| Forky | `_forky_amd64.deb` | `_forky_arm64.deb` | `_forky_armhf.deb` |

For a specific commit, open the [CircleCI pipeline](https://app.circleci.com/pipelines/github/F4FXL/DStarGateway?filter=all)
and select **Artifacts** in `<codename>_<architecture>_test_package`.
For example, `trixie_armhf_test_package` stores its files under `trixie/armhf/`.
Download `dstargateway_<version>_<architecture>.deb`. CircleCI keeps the
original filename from dpkg, so keep downloads for different Debian releases
in separate directories. The `dstargateway-dbgsym` package is for debugging.
The `.changes` and `.buildinfo` files describe the build.

These are unsigned project builds. Use a trusted build for your release
and architecture. If your architecture is missing, for example on an ARM
hotspot, [build locally](#building-locally) on the target system.

## Installation and first start

If migrating from `make install`, back up your configuration and local host
files first. Stop the old services and check for units in `/etc/systemd/system/`
that would override the packaged units. The package does not migrate files
from `/usr/local/`.

From a directory containing just one matching gateway package, run

```sh
sudo apt install ./dstargateway_*.deb
sudoedit /etc/dstargateway/dstargateway.cfg
```

Both services are disabled on first installation. Set your callsign, module,
controller and network settings before starting the gateway. See the
[configuration guide](../README.md#37-configuring). Leave `daemon=false`
under systemd. The package includes GPSD and MQTT support. Its default
configuration uses a fixed APRS position and disables MQTT. To use a broker,
set `enabled=true` in `[MQTT]` and follow the [MQTT guide](MQTT.md).

```sh
sudo systemctl enable --now dstargateway.service
systemctl status dstargateway.service
```

If startup stalls, check `host google.com`. The gateway unit waits for this
lookup to succeed. Use `sudo journalctl -u dstargateway.service -b` to
inspect startup messages.

Only enable the time server if you need it.

```sh
sudoedit /etc/dstargateway/dgwtimeserver.cfg
sudo systemctl enable --now dgwtimeserver.service
```

## Files and upgrades

| Path | Contents |
| --- | --- |
| `/usr/bin/` | Gateway, time server, remote control and transmission utilities |
| `/etc/dstargateway/` | `dstargateway.cfg`, `dgwtimeserver.cfg` and `dgwremotecontrol.cfg` |
| `/etc/dstargateway/hostsfiles.d/` | Local TXT and JSON overrides |
| `/var/lib/dstargateway/` | Downloaded host files |
| `/usr/share/dstargateway/` | Voice data and indexes |
| `/var/log/dstargateway/` | Log files |
| `/run/dstargateway/` | Runtime files |

The services run as `dstar`. Keep local overrides readable by this account.
The gateway manages [host file updates](../README.md#38-updating-host-files).
To request an immediate refresh on a running gateway, use
`sudo systemctl kill --kill-whom=main --signal=SIGUSR1 dstargateway.service`.

Back up local changes before upgrading. Download the new package for your
Debian release and run `sudo apt install ./dstargateway_*.deb` in a directory
containing only that gateway package. GitHub downloads do not configure an
APT repository.

When switching Debian releases, download the package for the new release.
If the DStarGateway version is unchanged, run
`sudo apt install --reinstall ./dstargateway_*.deb` with only that file in the
directory. The two builds can depend on different library versions.

Check any configuration prompts from dpkg. Schedule upgrades outside a
QSO as running services may restart.

`sudo apt remove dstargateway` keeps the configuration.
`sudo apt purge dstargateway` also removes the packaged configuration files.
Check for remaining local overrides, downloads and logs before reusing a station.

## Package versions

All six packages from a pipeline share the same Debian version. Only the
GitHub download filename includes the Debian codename.

For `develop`, `feature/*` and `bugfix/*`, CircleCI uses the pipeline number
and the first eight characters of the Git commit. For example, pipeline 704
produced `1.1~pre704+gitd8e47d3d-1`. Rerunning a job in the same pipeline
keeps its version.

Tagging `v1.1` would produce version `1.1-1~dgw1`, which sorts
after the development builds and before Debian revision `1.1-1`. The GitHub
download for Trixie on 32-bit ARM would be
`dstargateway_1.1-1~dgw1_trixie_armhf.deb`.

On development branches, only the job's copy of an `UNRELEASED` entry changes.
Local builds and release branches keep the checked-in version.
When starting a new development cycle, set the top entry in
`debian/changelog` to a snapshot of the next release, such as `1.2~git20270101-1`.

## Building locally

CircleCI cross-compiles `armhf` in an `amd64` container and runs ARM binaries
under QEMU. The installation tests use a separate ARMv7 container. A native
build on the target machine needs neither QEMU nor a cross-compiler.

Use a clean checkout on the target Debian release. Run these commands
from the repository root. APT reads the build dependencies from
[debian/control](../debian/control). Build as a regular user.

```sh
sudo apt update
sudo apt install build-essential lintian
sudo apt-get build-dep ./
dpkg-buildpackage -us -uc -b -j2
version=$(dpkg-parsechangelog -S Version)
arch=$(dpkg --print-architecture)
lintian -I "../dstargateway_${version}_${arch}.changes"
```

The build runs the upstream tests and writes the binary packages and
metadata to the parent directory. To install this specific build, run
`sudo apt install "../dstargateway_${version}_${arch}.deb"` in the same shell.

## Testing without installing on the host

After a local build, run the launcher from the repository root.

```sh
sudo apt install mmdebstrap
sudo debian/tests/run-chroot
```

The launcher selects the package in the parent directory and tests
installation, upgrade, removal and purge in a disposable Debian chroot.
Only use trusted packages and source trees. Never run `debian/tests/lifecycle`
directly on a station. The chroot skips live systemd service checks.
See [debian/README.tests](../debian/README.tests) for suite selection,
the expected non-empty directory warning and optional VM tests.

