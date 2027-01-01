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

TEST(IPEndpoint, DefaultHasNoDestination)
{
	const CIPEndpoint endpoint;
	EXPECT_FALSE(endpoint.getAddress().isValid()) << "A default endpoint should have no valid address.";
	EXPECT_EQ(endpoint.getPort(), 0U) << "A default endpoint should have port zero.";
	EXPECT_TRUE(endpoint.toString().empty()) << "An unset endpoint should format as an empty string.";
}

TEST(IPEndpoint, PortChangesPreserveAddressAndOriginalCopy)
{
	const CIPEndpoint original(CIPAddress("192.0.2.1"), 30051U);
	auto copy = original;
	EXPECT_EQ(copy, original) << "A copy should preserve the address and port.";
	copy.setPort(65535U);
	EXPECT_EQ(copy.getPort(), 65535U) << "The highest valid UDP port should survive assignment.";
	EXPECT_EQ(copy.getAddress(), original.getAddress()) << "Changing the port should preserve the address.";
	EXPECT_NE(copy, original) << "Endpoints with different ports should compare unequal.";
	EXPECT_EQ(original.getPort(), 30051U) << "Updating the copy should leave the original port at 30051.";
	copy.setPort(0U);
	EXPECT_EQ(copy.toString(), "192.0.2.1:0") << "Port zero should remain visible in the formatted endpoint.";
}

TEST(IPEndpoint, EqualityIncludesAddressFamilyAndScope)
{
	const CIPEndpoint peer(CIPAddress("2001:db8::1"), 40000U);
	EXPECT_EQ(peer, CIPEndpoint(CIPAddress("2001:0db8:0:0:0:0:0:1"), 40000U))
		<< "Equivalent IPv6 spellings should identify the same endpoint.";
	EXPECT_NE(peer, CIPEndpoint(CIPAddress("2001:db8::2"), 40000U))
		<< "Different IPv6 addresses should differ even on the same port.";
	EXPECT_NE(peer, CIPEndpoint(CIPAddress("192.0.2.1"), 40000U))
		<< "Different address families should identify distinct endpoints.";
	EXPECT_NE(CIPEndpoint(CIPAddress("fe80::1%1"), 40000U),
	          CIPEndpoint(CIPAddress("fe80::1%2"), 40000U))
		<< "Link-local endpoints on different interfaces should compare unequal.";
	EXPECT_EQ(peer.toString(), "[2001:db8::1]:40000")
		<< "IPv6 formatting should compress the address and enclose it in brackets.";
}
