/*
 *   Copyright (c) 2021-2026 by Geoffrey Merck F4FXL / KC3FRA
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

#include "IPEndpoint.h"
#include <gtest/gtest.h>

TEST(NetUtils_match, MatchIPAndPort_differentFamilySamePort)
{
    EXPECT_NE(CIPEndpoint(CIPAddress("127.0.0.1"), 123), CIPEndpoint(CIPAddress("::1"), 123))
        << "IPv4 and IPv6 loopback are distinct even on the same port.";
}

TEST(NetUtils_match, MatchIPAndPort_SameFamilySamePort)
{
    EXPECT_EQ(CIPEndpoint(CIPAddress("::1"), 123), CIPEndpoint(CIPAddress("0:0:0:0:0:0:0:1"), 123))
        << "Equivalent IPv6 spellings should identify the same endpoint.";
}

TEST(NetUtils_match, MatchIPAndPort_SameFamilyDifferentPort)
{
    const CIPAddress address("::1");
    EXPECT_NE(CIPEndpoint(address, 123), CIPEndpoint(address, 456))
        << "Different ports must identify distinct endpoints.";
}

TEST(NetUtils_match, MatchIP_SameFamilyDifferentPort)
{
    const CIPEndpoint first(CIPAddress("::1"), 123), second(CIPAddress("::1"), 456);
    EXPECT_EQ(first.getAddress(), second.getAddress()) << "Address comparison should ignore ports.";
}

TEST(NetUtils_match, ScopeDistinguishesLinkLocalPeers)
{
    const CIPEndpoint first(CIPAddress("fe80::1%1"), 123), second(CIPAddress("fe80::1%2"), 123);
    EXPECT_NE(first.getAddress(), second.getAddress()) << "A link-local address includes its interface scope.";
    EXPECT_NE(first, second) << "The same port on different interfaces must not match.";
}
