#!/bin/bash
# Copyright (c) 2026-2027 by Geoffrey Merck F4FXL / KC3FRA
# SPDX-License-Identifier: GPL-2.0-or-later
set -eo pipefail

dest="/tmp/packages/$SUITE/$ARCH"
if [ "$ARCH" = armhf ] && [ "$(dpkg --print-architecture)" = amd64 ] && [ "$1" != cross-build ]; then
    sudo apt-get update
    # Resolute's ARM tar uses openat2, which Noble's QEMU 8.2 cannot emulate.
    sudo apt-get install -y --no-install-recommends qemu-user qemu-user-binfmt
    qemu-arm --version
    # Refresh the pinned interpreter even if the VM already registered one.
    sudo systemctl restart systemd-binfmt
    grep '^flags:.*F' /proc/sys/fs/binfmt_misc/qemu-arm
    mkdir -p "$dest" /tmp/validated
    # Build with native tools. Keep the installation test entirely on ARMv7.
    case "$1" in
        build) platform=linux/amd64; action=cross-build ;;
        test)  platform=linux/arm/v7; action=test ;;
        *) exit 1 ;;
    esac
    docker run --rm --platform "$platform" \
        -e SUITE -e ARCH -e PIPELINE_NUMBER -e CIRCLE_TAG -e CIRCLE_BRANCH -e CIRCLE_SHA1 \
        -v "$PWD:/build/src" -w /build/src -v "$dest:$dest" -v /tmp/validated:/tmp/validated \
        -v "$(realpath "$0"):/debian.sh:ro" "$PACKAGE_IMAGE" bash /debian.sh "$action"
    exit 0
fi

host_options=()
compiler=()
if [ "$1" = cross-build ]; then
    test "$(dpkg --print-architecture)" = amd64
    test "$ARCH" = armhf
    dpkg --add-architecture "$ARCH"
    host_options=(-a"$ARCH")
    compiler=(crossbuild-essential-armhf)
else
    test "$1" = build || test "$1" = test
    test "$(dpkg --print-architecture)" = "$ARCH"
fi
# Read the target container, never the VM hosting QEMU.
. /etc/os-release
test "${VERSION_CODENAME:-$SUITE}" = "$SUITE"
if [ "$1" = cross-build ] && [ "$ID" = ubuntu ]; then
    # Ubuntu publishes ARM packages on ports, outside the amd64 archive.
    sources=/etc/apt/sources.list.d/ubuntu.sources
    sed -i '/^Types:/a Architectures: amd64' "$sources"
    sed -e 's/^Architectures: amd64$/Architectures: armhf/' \
        -e 's|^URIs:.*|URIs: http://ports.ubuntu.com/ubuntu-ports/|' \
        "$sources" > /etc/apt/sources.list.d/ubuntu-armhf.sources
fi
# Keep the distribution's debug package extension in both artifact stages.
debug_ext=deb
if [ "$ID" = ubuntu ]; then
    debug_ext=ddeb
fi
export DEBIAN_FRONTEND=noninteractive
cat /proc/net/if_inet6 /etc/hosts
apt-get update
if [ "$1" = test ]; then
    apt-get install -y --no-install-recommends systemd
    cd "$dest"
    sh lifecycle --disposable ./dstargateway_*.deb
    # CircleCI also collects artifacts after a failed step.
    mkdir -p /tmp/validated
    mv dstargateway_*.deb dstargateway-dbgsym_*."$debug_ext" *.buildinfo *.changes /tmp/validated/
    exit 0
fi

apt-get install -y --no-install-recommends build-essential lintian git "${compiler[@]}"
if [ "$ARCH" = armhf ]; then
    # The VM user owns the checkout mounted into this disposable container.
    # dh_auto_build resets HOME, so use the container configuration.
    git config --system --add safe.directory "$PWD"
fi
apt-get build-dep "${host_options[@]}" -y --no-install-recommends ./

set_version() {
    if [ -n "${CIRCLE_TAG:-}" ]; then
      # Project builds sort below Debian's first revision of the same release.
      version="${CIRCLE_TAG#v}-1~dgw1"
    else
      case "${CIRCLE_BRANCH:-}" in
        develop|feature/*|bugfix/*) ;;
        *) return 0 ;;
      esac
      [ "$(dpkg-parsechangelog -S Distribution)" = UNRELEASED ] || return 0
      current=$(dpkg-parsechangelog -S Version)
      upstream=${current%-*}
      target=${upstream%%~*}
      version="${target}~pre${PIPELINE_NUMBER}+git${CIRCLE_SHA1:0:8}-${current##*-}"
      dpkg --compare-versions "$version" gt "$current"
      dpkg --compare-versions "$version" lt "$target-1~dgw1"
    fi
    dpkg --validate-version "$version"
    # Only change the version in this job's disposable checkout.
    sed -i "1s/([^)]*)/($version)/" debian/changelog
    test "$(dpkg-parsechangelog -S Version)" = "$version"
    echo "Debian package version: $version"
}
set_version

# Exercise both address families without depending on external DNS.
export DSTARGW_TEST_DUALSTACK_HOST=dualstack.test RESOLV_MULTI=on
printf '127.0.0.1 %s\n::1 %s\n' "$DSTARGW_TEST_DUALSTACK_HOST" "$DSTARGW_TEST_DUALSTACK_HOST" >> /etc/hosts
dpkg-buildpackage "${host_options[@]}" -us -uc -b -j3
test "$(dpkg-deb -f ../dstargateway_*.deb Architecture)" = "$ARCH"
lintian --allow-root --fail-on error -I ../dstargateway_*.changes
mkdir -p "$dest"
cp ../dstargateway_*.deb ../dstargateway-dbgsym_*."$debug_ext" "$dest/"
cp ../dstargateway_*.buildinfo ../dstargateway_*.changes "$dest/"
cp debian/tests/lifecycle .circleci/debian.sh "$dest/"
