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

#include "NetUtils.h"
#include <cstdlib>
#include <gtest/gtest.h>

TEST(NetUtils_lookupV4, DualStackHost)
{
    const char* host = std::getenv("DSTARGW_TEST_DUALSTACK_HOST");
    if (host == nullptr)
        host = "google.fr";
    const auto addresses = CIPAddress::resolve(host);
    EXPECT_TRUE(CNetUtils::selectAddress(addresses, IPS_IPV4).isIPv4())
        << "Expected a usable address for IPS_IPV4 from " << host;
}

TEST(NetUtils_lookupV4, erroneousAddress)
{
    const auto addresses = CIPAddress::resolve("missing.invalid");
    EXPECT_TRUE(addresses.empty()) << "The reserved invalid domain should not resolve.";
    EXPECT_FALSE(CNetUtils::selectAddress(addresses, IPS_IPV4).isValid())
        << "An unresolved name must not produce a destination.";
}

TEST(NetUtils_lookupV4, addressWithNoIPV4)
{
    const auto addresses = CIPAddress::resolve("2001:db8::17");
    ASSERT_EQ(addresses.size(), 1U) << "The opposite-family literal must resolve before selection.";
    EXPECT_FALSE(CNetUtils::selectAddress(addresses, IPS_IPV4).isValid())
        << "The opposite family must not be used as a fallback.";
}
