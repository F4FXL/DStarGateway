#!/bin/bash
# Copyright (c) 2026 by Geoffrey Merck F4FXL / KC3FRA
# SPDX-License-Identifier: GPL-2.0-or-later
set -eo pipefail

dest="/tmp/packages/$SUITE/$ARCH"
if [ "$ARCH" = armhf ] && [ "$(dpkg --print-architecture)" = amd64 ]; then
    sudo apt-get update
    sudo apt-get install -y --no-install-recommends qemu-user-static
    if ! grep -qs '^flags:.*F' /proc/sys/fs/binfmt_misc/qemu-arm; then
        sudo systemctl restart systemd-binfmt
    fi
    grep '^flags:.*F' /proc/sys/fs/binfmt_misc/qemu-arm
    mkdir -p "$dest" /tmp/validated
    docker run --rm --platform linux/arm/v7 \
        -e SUITE -e ARCH -e PIPELINE_NUMBER -e CIRCLE_TAG -e CIRCLE_BRANCH -e CIRCLE_SHA1 \
        -v "$PWD:/build/src" -w /build/src -v "$dest:$dest" -v /tmp/validated:/tmp/validated \
        -v "$(realpath "$0"):/debian.sh:ro" "debian:$SUITE-slim" bash /debian.sh "$1"
    exit 0
fi

test "$(dpkg --print-architecture)" = "$ARCH"
# Read the target container, never the VM hosting QEMU.
. /etc/os-release
test "${VERSION_CODENAME:-$SUITE}" = "$SUITE"
export DEBIAN_FRONTEND=noninteractive
cat /proc/net/if_inet6 /etc/hosts
apt-get update
if [ "$1" = test ]; then
    apt-get install -y --no-install-recommends systemd
    cd "$dest"
    sh lifecycle --disposable ./dstargateway_*.deb
    # CircleCI also collects artifacts after a failed step.
    mkdir -p /tmp/validated
    mv *.deb *.buildinfo *.changes /tmp/validated/
    exit 0
fi

test "$1" = build
apt-get install -y --no-install-recommends build-essential lintian git
if [ "$ARCH" = armhf ]; then
    # The VM user owns the checkout mounted into this disposable container.
    # dh_auto_build resets HOME, so use the container configuration.
    git config --system --add safe.directory "$PWD"
fi
apt-get build-dep -y --no-install-recommends ./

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
dpkg-buildpackage -us -uc -b -j3
lintian --allow-root --fail-on error -I ../dstargateway_*.changes
mkdir -p "$dest"
cp ../dstargateway_*.deb ../dstargateway-dbgsym_*.deb "$dest/"
cp ../dstargateway_*.buildinfo ../dstargateway_*.changes "$dest/"
cp debian/tests/lifecycle .circleci/debian.sh "$dest/"
