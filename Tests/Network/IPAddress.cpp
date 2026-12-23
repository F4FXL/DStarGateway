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

#include "IPAddress.h"
#include <gtest/gtest.h>
#include <algorithm>

TEST(IPAddress, PublicFamily)
{
	EXPECT_EQ(CIPAddress().getFamily(), CIPAddress::Family::Invalid) << "An unset address has no family.";
	EXPECT_EQ(CIPAddress("bad").getFamily(), CIPAddress::Family::Invalid) << "Malformed literals have no family.";
	EXPECT_EQ(CIPAddress("0.0.0.0").getFamily(), CIPAddress::Family::IPv4) << "An IPv4 wildcard retains its family.";
	EXPECT_EQ(CIPAddress("::").getFamily(), CIPAddress::Family::IPv6) << "An IPv6 wildcard retains its family.";
	EXPECT_EQ(CIPAddress("fe80::1%1").getFamily(), CIPAddress::Family::IPv6) << "A scope ID must not change the family.";
}

TEST(IPAddress, InvalidIsDistinctFromWildcard)
{
	const CIPAddress invalid;
	EXPECT_FALSE(invalid.isValid()) << "A default address should be invalid.";
	EXPECT_FALSE(invalid.isIPv4()) << "An unset address has no IPv4 family.";
	EXPECT_FALSE(invalid.isIPv6()) << "An unset address has no IPv6 family.";
	EXPECT_FALSE(invalid.isLoopback()) << "An unset address is not a loopback address.";
	EXPECT_TRUE(invalid.toString().empty()) << "An unset address should format as an empty string.";
	for (const auto* literal : {"0.0.0.0", "::"}) {
		const CIPAddress wildcard(literal);
		EXPECT_TRUE(wildcard.isValid()) << "A wildcard should be a valid bind address.";
		EXPECT_NE(wildcard, invalid) << "A wildcard should differ from an unset address.";
		EXPECT_FALSE(wildcard.isLoopback()) << "A wildcard should not identify loopback.";
	}
}

TEST(IPAddress, RejectsMalformedLiteralsAndHostNames)
{
	for (const auto* literal : {"", "256.0.0.1", "2001:db8:::1", "[::1]", "127.0.0.1:42", "localhost"}) {
		SCOPED_TRACE(literal);
		EXPECT_FALSE(CIPAddress(literal).isValid())
			<< "The numeric address parser should reject malformed literals and host names.";
	}
}

TEST(IPAddress, RoundTripsBothFamilies)
{
	for (const auto* literal : {"192.0.2.1", "255.255.255.255", "2001:db8::abcd", "::ffff:192.0.2.1"}) {
		SCOPED_TRACE(literal);
		const CIPAddress addr(literal);
		ASSERT_TRUE(addr.isValid()) << "The parser should accept this numeric address.";
		EXPECT_EQ(CIPAddress(addr.toString()), addr) << "Formatting and parsing should preserve the address.";
		EXPECT_NE(addr.isIPv4(), addr.isIPv6()) << "Each valid address should belong to exactly one family.";
		EXPECT_FALSE(addr.isLoopback()) << "This test address should not identify loopback.";
	}
	EXPECT_NE(CIPAddress("192.0.2.1"), CIPAddress("::ffff:192.0.2.1"))
		<< "IPv4 and IPv4-mapped IPv6 addresses should remain distinct.";
}

TEST(IPAddress, ScopeSurvivesTextConversion)
{
	const CIPAddress scoped("fe80::1234%1");
	ASSERT_TRUE(scoped.isIPv6()) << "A link-local literal with an interface index should parse as IPv6.";
	EXPECT_NE(scoped, CIPAddress("fe80::1234")) << "A scope ID should affect address equality.";
	// The OS may format the interface index as an interface name.
	EXPECT_EQ(CIPAddress(scoped.toString()), scoped)
		<< "Formatting and parsing should preserve the interface scope.";
}

TEST(IPAddress, ResolveLiteralReturnsOnlyThatAddress)
{
	for (const auto* literal : {"192.0.2.45", "2001:db8::45"}) {
		auto results = CIPAddress::resolve(literal);
		ASSERT_EQ(results.size(), 1U) << "A numeric literal should resolve to exactly one address for " << literal;
		EXPECT_EQ(results.front(), CIPAddress(literal)) << "Resolution should preserve the literal " << literal;
	}
}

TEST(IPAddress, LocalhostReturnsDistinctValidCandidates)
{
	const auto addresses = CIPAddress::resolve("localhost");
	ASSERT_FALSE(addresses.empty()) << "localhost should resolve to at least one address.";
	for (const auto& address : addresses) {
		EXPECT_TRUE(address.isValid()) << "Every localhost candidate should be valid.";
		EXPECT_EQ(std::count(addresses.begin(), addresses.end(), address), 1)
			<< "Each localhost address should occur only once.";
	}
}
