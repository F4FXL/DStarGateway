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

#include "G2Destination.h"
#include "UDPReaderWriter.h"
#include <gtest/gtest.h>
#include <chrono>
#include <thread>

TEST(G2Destination, LocalTransmitters)
{
	EXPECT_EQ(CIPEndpoint(CIPAddress("127.0.0.1"), 40000U), CG2Destination::local())
		<< "Text and voice must target the local gateway without DNS resolution.";
}

TEST(G2Destination, StandardPortFollowsTheSelectedAddress)
{
	EXPECT_EQ(CG2Destination::getPort(CIPAddress()), 0U) << "An invalid address must not imply a family.";
	EXPECT_EQ(CG2Destination::fromAddress(CIPAddress("::")), CIPEndpoint()) << "A wildcard must not become a destination.";
	EXPECT_EQ(CG2Destination::fromAddress(CIPAddress("192.0.2.1")), CIPEndpoint(CIPAddress("192.0.2.1"), 40000U))
		<< "Keep the IPv4 gateway on its legacy UDP port.";
	EXPECT_EQ(CG2Destination::fromAddress(CIPAddress("2001:db8::1")), CIPEndpoint(CIPAddress("2001:db8::1"), 9011U))
		<< "An IPv6 gateway should use the QuadNet UDP routing port.";
}

TEST(G2Destination, RejectInvalidTargets)
{
	for (const char* host : {"", "0.0.0.0", "::", "255.255.255.255", "[::1]:40000"}) {
		const auto target = CG2Destination::resolve(host);
		EXPECT_FALSE(target.getAddress().isValid()) << "Reject unusable G2 destination '" << host << "'.";
	}
}

TEST(G2Destination, LocalHostname)
{
	const auto target = CG2Destination::resolve("localhost");
	EXPECT_TRUE(target.getAddress().isLoopback()) << "localhost should resolve to a loopback address.";
	EXPECT_EQ(target.getAddress().isIPv6() ? 9011U : 40000U, target.getPort()) << "A hostname should use the standard G2 port.";
	for (const auto& address : CIPAddress::resolve("localhost")) {
		if (address.isIPv4()) {
			EXPECT_TRUE(target.getAddress().isIPv4()) << "Prefer IPv4 when localhost supports both families.";
		}
	}
}

namespace {
class G2Utility : public ::testing::TestWithParam<bool> {};

TEST_P(G2Utility, SendToGateway)
{
	const std::string host = GetParam() ? "::1" : "127.0.0.1";
	auto target = CG2Destination::resolve(host);
	ASSERT_EQ(CIPEndpoint(CIPAddress(host), GetParam() ? 9011U : 40000U), target) << "Preserve the literal and the G2 port.";
	CUDPReaderWriter receiver(host, 0U);
	if (!receiver.open()) {
		if (GetParam())
			GTEST_SKIP() << "IPv6 loopback is unavailable.";
		FAIL() << "The simulated IPv4 gateway should bind.";
	}

	// Avoid taking a standard G2 port from a running gateway.
	target.setPort(receiver.getPort());
	CUDPReaderWriter sender(CG2Destination::bindAddress(target), 0U);
	ASSERT_TRUE(sender.open()) << "The utility should bind a socket for " << host;
	const unsigned char bytes[] = {'D', 'S', 'V', 'T'};
	ASSERT_TRUE(sender.write(bytes, sizeof(bytes), target)) << "The selected socket must reach " << host;
	CIPEndpoint source;
	unsigned char packet[8]{};
	int length = 0;
	for (int i = 0; i < 100 && length == 0; ++i) {
		length = receiver.read(packet, sizeof(packet), source);
		if (length == 0)
			std::this_thread::sleep_for(std::chrono::milliseconds(2));
	}
	ASSERT_EQ(4, length) << "The simulated gateway should receive the whole marker.";
	EXPECT_EQ(CIPEndpoint(CIPAddress(host), sender.getPort()), source) << "Keep the selected family and sender port.";
	EXPECT_EQ("DSVT", std::string(reinterpret_cast<char*>(packet), length)) << "Preserve the G2 marker.";
}

INSTANTIATE_TEST_SUITE_P(Loopback, G2Utility, ::testing::Bool());
}
