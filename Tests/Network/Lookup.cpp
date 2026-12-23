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

TEST(Lookup, SelectAddressRespectsFamilyAndResolverOrder)
{
	const CIPAddress v4("192.0.2.17"), v6("2001:db8::17");
	const std::vector<CIPAddress> candidates{v4, v6, CIPAddress("192.0.2.18"), CIPAddress("2001:db8::18")};
	EXPECT_EQ(CNetUtils::selectAddress(candidates, IPS_DUAL_PREFER_IPV6), v6)
		<< "IPv6 preference should select the first AAAA record.";
	EXPECT_EQ(CNetUtils::selectAddress(candidates, IPS_DUAL_PREFER_IPV4), v4)
		<< "IPv4 preference should select the first A record.";
	EXPECT_EQ(CNetUtils::selectAddress(candidates, IPS_IPV4 | IPS_PREFER_IPV6), v4)
		<< "An IPv4-only socket should override the IPv6 preference.";
	EXPECT_EQ(CNetUtils::selectAddress(candidates, IPS_IPV6), v6)
		<< "An IPv6-only socket should override the IPv4 preference.";
	EXPECT_FALSE(CNetUtils::selectAddress(candidates, IPS_NONE).isValid())
		<< "Closed sockets should leave no usable destination.";
}

TEST(Lookup, SelectAddressSkipsUnusableDestinations)
{
	std::vector<CIPAddress> candidates{CIPAddress(), CIPAddress("::"), CIPAddress("0.0.0.0"), CIPAddress("255.255.255.255")};
	EXPECT_FALSE(CNetUtils::selectAddress(candidates, IPS_DUAL_PREFER_IPV4).isValid())
		<< "Invalid, wildcard and broadcast addresses should be rejected.";
	candidates.emplace_back("fe80::1%1");
	EXPECT_EQ(CNetUtils::selectAddress(candidates, IPS_DUAL_PREFER_IPV4), CIPAddress("fe80::1%1"))
		<< "Fallback should retain the scope of the only usable IPv6 destination.";
	EXPECT_FALSE(CNetUtils::selectAddress(candidates, IPS_IPV4).isValid())
		<< "An IPv4-only socket should reject an IPv6-only result.";
}


TEST(Lookup, SelectionFlagsDoNotEnableExtraFamilies)
{
	const CIPAddress v4("192.0.2.17"), v6("2001:db8::17");
	const std::vector<CIPAddress> candidates{v6, v4};
	uint8_t flags = IPS_PREFER_IPV6;
	EXPECT_FALSE(CNetUtils::selectAddress(candidates, flags).isValid())
		<< "A preference without an enabled family must not select a destination.";
	flags |= IPS_IPV6;
	EXPECT_EQ(CNetUtils::selectAddress(candidates, flags), v6)
		<< "An IPv6-only selection should honor an available IPv6 candidate.";
	EXPECT_FALSE(CNetUtils::selectAddress({v4}, flags).isValid())
		<< "IPv6-only selection must not fall back to IPv4.";
	flags |= IPS_IPV4;
	EXPECT_EQ(flags, IPS_DUAL_PREFER_IPV6) << "Combining both families should preserve the preference.";
	EXPECT_EQ(CNetUtils::selectAddress({v4}, flags), v4)
		<< "Dual mode should fall back when the preferred family has no candidate.";
	EXPECT_EQ(CNetUtils::selectAddress(candidates, flags & IPS_DUAL), v4)
		<< "Removing the preference should restore IPv4 priority.";
}

TEST(Lookup, BindFamiliesMatchConfiguredLocalAddresses)
{
	const CIPAddress v4("0.0.0.0"), v6("::"), empty;
	EXPECT_EQ(CNetUtils::bindFamilies(v4, v6), IPS_DUAL) << "Both wildcard bindings should be enabled.";
	EXPECT_EQ(CNetUtils::bindFamilies(v4, empty), IPS_IPV4) << "An empty IPv6 bind should disable IPv6.";
	EXPECT_EQ(CNetUtils::bindFamilies(empty, v6), IPS_IPV6) << "An empty IPv4 bind should disable IPv4.";
	EXPECT_EQ(CNetUtils::bindFamilies(v6, v4), IPS_NONE) << "Bindings in the wrong slots must not enable a family.";
}
