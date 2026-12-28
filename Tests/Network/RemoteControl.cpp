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

#include "RemoteProtocolHandler.h"
#include "../../DGWRemoteControl/RemoteControlRemoteControlHandler.h"
#include "SHA256.h"
#include <gtest/gtest.h>
#include <chrono>
#include <cstring>
#include <thread>

namespace {
using Client = CRemoteControlRemoteControlHandler;

template<typename Handler, typename Type>
Type receive(Handler& handler, Type idle)
{
	for (int i = 0; i < 100; ++i) {
		const auto type = handler.readType();
		if (type != idle)
			return type;
		std::this_thread::sleep_for(std::chrono::milliseconds(2));
	}
	return idle;
}

void exchange(CRemoteProtocolHandler& server, const std::string& host)
{
	Client client(host, server.getPort());
	ASSERT_TRUE(client.open()) << host;
	ASSERT_TRUE(client.login());
	ASSERT_EQ(receive(server, RPHT_NONE), RPHT_LOGIN);
	ASSERT_TRUE(server.sendRandom(123456U));
	ASSERT_EQ(receive(client, RCT_NONE), RCT_RANDOM);
	const uint32_t challenge = client.readRandom();
	ASSERT_EQ(challenge, 123456U);

	unsigned char input[8] = {};
	std::memcpy(input, &challenge, sizeof(challenge));
	std::memcpy(input + sizeof(challenge), "test", 4U);
	unsigned char hash[32] = {};
	CSHA256 sha;
	sha.buffer(input, sizeof(input), hash);
	ASSERT_TRUE(client.sendHash(hash, sizeof(hash)));
	ASSERT_EQ(receive(server, RPHT_NONE), RPHT_HASH);
	ASSERT_TRUE(server.readHash("test", 123456U));
	server.setLoggedIn(true);
	ASSERT_TRUE(server.sendACK());
	ASSERT_EQ(receive(client, RCT_NONE), RCT_ACK);
	client.setLoggedIn(true);

	ASSERT_TRUE(client.link("F5ZEE  B", RECONNECT_NEVER, "XLX208 C"));
	ASSERT_EQ(receive(server, RPHT_NONE), RPHT_LINK);
	std::string callsign, reflector;
	RECONNECT reconnect;
	ASSERT_TRUE(server.readLink(callsign, reconnect, reflector));
	EXPECT_EQ(callsign, "F5ZEE  B");
	EXPECT_EQ(reflector, "XLX208 C");
	EXPECT_EQ(reconnect, RECONNECT_NEVER);
	ASSERT_TRUE(server.sendACK());
	ASSERT_EQ(receive(client, RCT_NONE), RCT_ACK);
	ASSERT_TRUE(client.logout());
	ASSERT_EQ(receive(server, RPHT_NONE), RPHT_LOGOUT);
	server.setLoggedIn(false);
}

TEST(RemoteControl, LegacyIPv4)
{
	CRemoteProtocolHandler server(0U, "127.0.0.1");
	ASSERT_TRUE(server.open());
	exchange(server, "127.0.0.1");
}

TEST(RemoteControl, DualUsesSamePort)
{
	CUDPReaderWriter probe("::1", 0U);
	if (!probe.open())
		GTEST_SKIP() << "IPv6 loopback unavailable";
	CRemoteProtocolHandler server(0U, "127.0.0.1", "::1");
	ASSERT_TRUE(server.open());
	exchange(server, "127.0.0.1");
	exchange(server, "::1");
}

TEST(RemoteControl, RepliesMustComeFromGatewayPort)
{
	CUDPReaderWriter gateway("127.0.0.1", 0U), other("127.0.0.1", 0U);
	ASSERT_TRUE(gateway.open());
	ASSERT_TRUE(other.open());
	Client client("127.0.0.1", gateway.getPort());
	ASSERT_TRUE(client.open());
	ASSERT_TRUE(client.login());
	unsigned char data[64];
	CIPEndpoint sender;
	ASSERT_EQ(gateway.read(data, sizeof(data), sender), 3);
	const unsigned char reply[] = "RNDabcd";
	ASSERT_TRUE(other.write(reply, 7U, sender));
	EXPECT_EQ(client.readType(), RCT_NONE);
	ASSERT_TRUE(gateway.write(reply, 7U, sender));
	EXPECT_EQ(receive(client, RCT_NONE), RCT_RANDOM);
}

TEST(RemoteControl, RejectionGoesToOtherPortAndPreservesSession)
{
	CRemoteProtocolHandler server(0U, "127.0.0.1");
	ASSERT_TRUE(server.open());
	Client client("127.0.0.1", server.getPort());
	ASSERT_TRUE(client.open());
	ASSERT_TRUE(client.login());
	ASSERT_EQ(receive(server, RPHT_NONE), RPHT_LOGIN);
	server.setLoggedIn(true);
	CUDPReaderWriter other("127.0.0.1", 0U);
	ASSERT_TRUE(other.open());
	const CIPEndpoint target(CIPAddress("127.0.0.1"), server.getPort());
	const unsigned char request[] = "GCS";
	ASSERT_TRUE(other.write(request, 3U, target));
	EXPECT_EQ(server.readType(), RPHT_NONE);
	unsigned char data[64];
	CIPEndpoint sender;
	ASSERT_GE(other.read(data, sizeof(data), sender), 3);
	EXPECT_EQ(std::string(reinterpret_cast<char*>(data), 3), "NAK");
	ASSERT_TRUE(server.sendACK());
	EXPECT_EQ(receive(client, RCT_NONE), RCT_ACK);
}

TEST(RemoteControl, LocalScriptIPv6)
{
	CUDPReaderWriter local("::1", 0U);
	if (!local.open())
		GTEST_SKIP() << "IPv6 loopback unavailable";
	CRemoteProtocolHandler server(0U, "", "::1");
	ASSERT_TRUE(server.open());
	const unsigned char request[] = "LKSF5ZEE  BXLX208 C0";
	ASSERT_TRUE(local.write(request, sizeof(request) - 1U, CIPEndpoint(CIPAddress("::1"), server.getPort())));
	EXPECT_EQ(receive(server, RPHT_NONE), RPHT_LINKSCR);
}
}

// Link takes a single token, while the dashboard and logs expect the unit.
TEST(RemoteControl, ReconnectFormatting)
{
	EXPECT_STREQ("10", reconnectToString(RECONNECT_10MINS));
	EXPECT_EQ("10 minutes", reconnectToDisplayString(RECONNECT_10MINS));
	EXPECT_STREQ("180", reconnectToString(RECONNECT_180MINS));
	EXPECT_EQ("180 minutes", reconnectToDisplayString(RECONNECT_180MINS));

	// Non-timed modes must never acquire a minutes suffix.
	EXPECT_EQ("never", reconnectToDisplayString(RECONNECT_NEVER));
	EXPECT_EQ("fixed", reconnectToDisplayString(RECONNECT_FIXED));
}
