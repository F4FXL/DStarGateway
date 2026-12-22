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
#include "NetUtils.h"
#include "UDPReaderWriter.h"
#include <gtest/gtest.h>
#include <algorithm>
#include <cstdlib>

TEST(Lookup, LegacyIPv4UsesNetworkByteOrder)
{
	const auto addr = CUDPReaderWriter::lookup("192.0.2.17");
	EXPECT_EQ(ntohl(addr.s_addr), 0xC0000211U) << "Legacy lookup should return 192.0.2.17 in network byte order.";
}

TEST(Lookup, LegacyIPv4RejectsIPv6OnlyResult)
{
	const auto results = CIPAddress::resolve("2001:db8::17");
	ASSERT_EQ(results.size(), 1U) << "An IPv6 literal should yield exactly one candidate.";
	ASSERT_TRUE(results.front().isIPv6()) << "The candidate should retain its IPv6 family.";
	EXPECT_EQ(CUDPReaderWriter::lookup("2001:db8::17").s_addr, INADDR_NONE)
		<< "IPv4 lookup should return INADDR_NONE for an IPv6-only result.";
}

TEST(Lookup, InvalidInputReturnsNoCandidates)
{
	for (const auto* host : {"", "invalid::address::literal"}) {
		SCOPED_TRACE(host);
		EXPECT_TRUE(CIPAddress::resolve(host).empty()) << "Invalid input should produce no address candidates.";
		EXPECT_EQ(CUDPReaderWriter::lookup(host).s_addr, INADDR_NONE)
			<< "Legacy lookup should report invalid input with INADDR_NONE.";
	}
}

TEST(Lookup, LegacyLookupSelectsFirstIPv4Candidate)
{
	const auto results = CIPAddress::resolve("localhost");
	ASSERT_FALSE(results.empty()) << "localhost should provide at least one candidate.";
	const auto first = std::find_if(results.begin(), results.end(),
		[](const CIPAddress& address) { return address.isIPv4(); });
	const auto addr = CUDPReaderWriter::lookup("localhost");
	if (first == results.end()) {
		EXPECT_EQ(addr.s_addr, INADDR_NONE) << "Without an IPv4 candidate legacy lookup should return INADDR_NONE.";
	} else {
		EXPECT_TRUE(first->isLoopback()) << "The first IPv4 localhost candidate should be a loopback address.";
		char text[INET_ADDRSTRLEN]{};
		ASSERT_NE(inet_ntop(AF_INET, &addr, text, sizeof(text)), nullptr)
			<< "The legacy result should convert to dotted decimal.";
		EXPECT_EQ(CIPAddress(text), *first)
			<< "Legacy lookup should select the first IPv4 candidate in resolver order.";
	}
}

TEST(Lookup, GenericLookupAcceptsBothFamilies)
{
	sockaddr_storage addr{};
	ASSERT_TRUE(CNetUtils::lookup("192.0.2.17", addr)) << "Generic lookup should accept an IPv4 literal.";
	EXPECT_EQ(addr.ss_family, AF_INET) << "The IPv4 result should carry AF_INET.";
	ASSERT_TRUE(CNetUtils::lookup("2001:db8::17", addr)) << "Generic lookup should accept an IPv6 literal.";
	EXPECT_EQ(addr.ss_family, AF_INET6) << "The IPv6 result should carry AF_INET6.";
}

// Use the same DNS fixture as NetUtils. For offline runs, a dual-stack
// hostname from /etc/hosts can be supplied explicitly.
TEST(Lookup, DualStackHost)
{
	const char* host = std::getenv("DSTARGW_TEST_DUALSTACK_HOST");
	if (host == nullptr)
		host = "google.fr";
	SCOPED_TRACE(host);
	const auto results = CIPAddress::resolve(host);
	ASSERT_FALSE(results.empty()) << "The dual-stack host should resolve to at least one address.";
	EXPECT_TRUE(std::any_of(results.begin(), results.end(),
		[](const CIPAddress& address) { return address.isIPv4(); }))
		<< "The dual-stack host should provide an IPv4 address.";
	EXPECT_TRUE(std::any_of(results.begin(), results.end(),
		[](const CIPAddress& address) { return address.isIPv6(); }))
		<< "The dual-stack host should provide an IPv6 address.";
	EXPECT_NE(CUDPReaderWriter::lookup(host).s_addr, INADDR_NONE)
		<< "Legacy lookup should find an IPv4 address for the dual-stack host.";
}
