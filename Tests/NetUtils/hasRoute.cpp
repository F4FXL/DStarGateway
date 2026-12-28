/*
 *   Copyright (c) 2026 by Geoffrey Merck F4FXL / KC3FRA
 *
 *   This program is free software; you can redistribute it and/or modify
 *   it under the terms of the GNU General Public License as published by
 *   the Free Software Foundation; either version 2 of the License, or
 *   (at your option) any later version.
 *
 *   This program is distributed in the hope that it will be useful,
 *   but WITHOUT ANY WARRANTY; without even the implied warranty of
 *   MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 *   GNU General Public License for more details.
 *
 *   You should have received a copy of the GNU General Public License
 *   along with this program; if not, write to the Free Software
 *   Foundation, Inc., 675 Mass Ave, Cambridge, MA 02139, USA.
 */

#include "NetUtils.h"
#include <gtest/gtest.h>
#include <cerrno>
#include <netinet/in.h>
#include <sys/socket.h>
#include <unistd.h>

TEST(NetUtils_hasRoute, IPv4Loopback)
{
    const CIPAddress loopback("127.0.0.1");
    EXPECT_TRUE(CNetUtils::hasRoute(loopback, CIPAddress("0.0.0.0"))) << "The kernel should select a loopback source without a listening service.";
    EXPECT_TRUE(CNetUtils::hasRoute(loopback, loopback)) << "An explicit local IPv4 bind must work too.";
}

TEST(NetUtils_hasRoute, IPv6Loopback)
{
    // Check OS support independently so a broken route check cannot skip itself.
    const int fd = ::socket(AF_INET6, SOCK_DGRAM, 0);
    if (fd < 0 && (errno == EAFNOSUPPORT || errno == EPROTONOSUPPORT))
        GTEST_SKIP() << "IPv6 unavailable";

    ASSERT_GE(fd, 0) << "Cannot open the IPv6 reference socket.";
    sockaddr_in6 local{};
    local.sin6_family = AF_INET6;
    local.sin6_addr = in6addr_loopback;
    const int result = ::bind(fd, reinterpret_cast<sockaddr*>(&local), sizeof(local));
    const int error = errno;
    ::close(fd);
    if (result < 0 && error == EADDRNOTAVAIL)
        GTEST_SKIP() << "IPv6 loopback unavailable";
    ASSERT_EQ(0, result) << "Cannot bind the reference socket to ::1.";

    const CIPAddress loopback("::1");
    EXPECT_TRUE(CNetUtils::hasRoute(loopback, CIPAddress("::"))) << "IPv6 loopback needs no global address or default route.";
    EXPECT_TRUE(CNetUtils::hasRoute(loopback, loopback)) << "The route check should respect an explicit IPv6 source.";
    const CIPAddress v4("127.0.0.1");
    const std::vector<CIPAddress> candidates{CIPAddress("fe80::1"), v4, loopback};
    EXPECT_EQ(loopback, CNetUtils::selectUDPAddress(candidates, IPS_DUAL_PREFER_IPV6, CIPAddress("::"))) << "Try later IPv6 candidates before falling back to IPv4.";
    EXPECT_EQ(v4, CNetUtils::selectUDPAddress(candidates, IPS_DUAL, CIPAddress("::"))) << "A usable IPv6 route must not override IPv4 preference.";
    EXPECT_FALSE(CNetUtils::hasRoute(CIPAddress("fe80::1"), CIPAddress("::"))) << "A link-local destination needs an interface scope when bound to ::.";
}

TEST(NetUtils_hasRoute, RejectInvalidEndpoints)
{
    const CIPAddress any4("0.0.0.0"), any6("::");
    EXPECT_FALSE(CNetUtils::hasRoute(CIPAddress(), any4)) << "An invalid destination cannot be routed.";
    EXPECT_FALSE(CNetUtils::hasRoute(CIPAddress("127.0.0.1"), CIPAddress())) << "An invalid bind must not become a wildcard.";
    EXPECT_FALSE(CNetUtils::hasRoute(any4, any4)) << "The IPv4 wildcard is only valid for binding.";
    EXPECT_FALSE(CNetUtils::hasRoute(any6, any6)) << "The IPv6 wildcard is only valid for binding.";
    EXPECT_FALSE(CNetUtils::hasRoute(CIPAddress("255.255.255.255"), any4)) << "Limited broadcast is not a gateway.";
    EXPECT_FALSE(CNetUtils::hasRoute(CIPAddress("127.0.0.1"), any6)) << "An IPv6 source cannot reach an IPv4 peer.";
    EXPECT_FALSE(CNetUtils::hasRoute(CIPAddress("::1"), any4)) << "An IPv4 source cannot reach an IPv6 peer.";
}

TEST(NetUtils_hasRoute, UDPFallbackHonoursOpenFamilies)
{
    const CIPAddress local6("::"), v4("127.0.0.1"), unscoped("fe80::1");
    const std::vector<CIPAddress> candidates{unscoped, v4};
    EXPECT_EQ(v4, CNetUtils::selectUDPAddress(candidates, IPS_DUAL_PREFER_IPV6, local6)) << "An unusable IPv6 route must not mask the IPv4 alternative.";
    EXPECT_FALSE(CNetUtils::selectUDPAddress(candidates, IPS_IPV6, local6).isValid()) << "Fallback must not enable an IPv4 socket that is closed.";
    EXPECT_FALSE(CNetUtils::selectUDPAddress({unscoped}, IPS_DUAL, local6).isValid()) << "An IPv6-only peer cannot be reached without a usable IPv6 route.";
    EXPECT_EQ(unscoped, CNetUtils::selectAddress(candidates, IPS_DUAL_PREFER_IPV6)) << "Directory selection must remain independent of the current network.";
}
