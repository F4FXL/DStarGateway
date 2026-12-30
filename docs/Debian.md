# DStarGateway on Debian

## Choosing a package

Check your Debian release and architecture on the target machine.

```sh
grep '^VERSION_CODENAME=' /etc/os-release
dpkg --print-architecture
```

For tagged versions, look for packages for your Debian release on the
[GitHub releases page](https://github.com/F4FXL/DStarGateway/releases).
These packages are built by the project. Older releases may only offer source code.

For the latest validated `develop` build, choose
[Debian Trixie (amd64)](https://github.com/F4FXL/DStarGateway/releases/download/develop-debs/dstargateway_trixie_amd64.deb)
or [Debian Forky (amd64)](https://github.com/F4FXL/DStarGateway/releases/download/develop-debs/dstargateway_forky_amd64.deb).
Check the [prerelease notes](https://github.com/F4FXL/DStarGateway/releases/tag/develop-debs)
for the source commit. The download links stay the same when the packages
are updated.

For a specific commit, open the [CircleCI pipeline](https://app.circleci.com/pipelines/github/F4FXL/DStarGateway?filter=all)
and select the corresponding workflow. Open **Artifacts** in
the test job for your release.

| Debian release | Job | Artifact directory |
| --- | --- | --- |
| Trixie | `trixie_test_package` | `trixie/` |
| Forky | `forky_test_package` | `forky/` |

Download `dstargateway_<version>_<architecture>.deb`. The two CircleCI jobs can
produce identical filenames with different library dependencies. Keep the
downloads in separate directories. The `dstargateway-dbgsym` package is
for debugging. The `.changes` and `.buildinfo` files describe the build.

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
APT repository. Use `--reinstall` only to reinstall the same version.
Check any configuration prompts from dpkg. Schedule upgrades outside a
QSO as running services may restart.

`sudo apt remove dstargateway` keeps the configuration.
`sudo apt purge dstargateway` also removes the packaged configuration files.
Check for remaining local overrides, downloads and logs before reusing a station.

## Package versions

For `develop`, `feature/*` and `bugfix/*`, CircleCI versions both packages
from the same pipeline number and the first eight characters of the Git
commit. For example, `1.1~pre679+git64773758-1` sorts after the original
`1.1~git20261229.ccb88468-1` snapshot and before `1.1-1`. Rerunning a job
in the same pipeline keeps its version.

On development branches, only the job's copy of an `UNRELEASED` entry changes.
Local builds and release branches keep the checked-in version.
When starting a new development cycle, set the top entry in
`debian/changelog` to a snapshot of the next release, such as `1.2~git20270101-1`.

## Building locally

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

