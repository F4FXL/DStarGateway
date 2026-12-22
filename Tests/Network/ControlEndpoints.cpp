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

#include "CCSData.h"
#include "ConnectData.h"
#include "PollData.h"
#include <gtest/gtest.h>
#include <array>

namespace {
const CIPEndpoint peer4(CIPAddress("192.0.2.1"), 40000U);
const CIPEndpoint peer6(CIPAddress("fe80::1%1"), 40001U);
constexpr unsigned int localPort = 30051U;

template<class Frame>
void checkPeer(const Frame& frame, const CIPEndpoint& peer)
{
	EXPECT_EQ(frame.getDestination(), peer);
	EXPECT_EQ(frame.getYourPort(), peer.getPort());
	EXPECT_EQ(frame.getMyPort(), localPort);
	EXPECT_EQ(frame.getYourAddress().s_addr, peer == peer4 ? htonl(0xC0000201U) : INADDR_NONE);
}

TEST(ControlEndpoints, LegacyAndCopies)
{
	const in_addr address{htonl(0xC0000201U)};
	CConnectData connect(CT_LINK1, address, peer4.getPort(), localPort);
	CPollData poll(address, peer4.getPort(), localPort);
	checkPeer(connect, peer4);
	checkPeer(poll, peer4);
	connect.setDestination(peer6);
	poll.setDestination(peer6);
	const auto savedConnect = connect;
	CPollData savedPoll;
	savedPoll = poll;
	connect.setDestination(peer4);
	poll.setDestination(peer4);
	checkPeer(savedConnect, peer6);
	checkPeer(savedPoll, peer6);
}

TEST(ControlEndpoints, ConnectDecoders)
{
	CConnectData reply("F5ZEE  B", "XRF999 A", CT_ACK, peer6, localPort);
	checkPeer(reply, peer6);
	std::array<unsigned char, 14> raw{}, other{};
	ASSERT_EQ(reply.getDExtraData(raw.data(), raw.size()), 14U);
	reply.setDestination(peer4);
	ASSERT_EQ(reply.getDExtraData(other.data(), other.size()), 14U);
	EXPECT_EQ(raw, other);

	CConnectData packet;
	ASSERT_TRUE(packet.setDExtraData(raw.data(), raw.size(), peer6, localPort));
	checkPeer(packet, peer6);
	EXPECT_EQ(packet.getType(), CT_ACK);
	ASSERT_TRUE(packet.setDCSData(raw.data(), raw.size(), peer4, localPort));
	checkPeer(packet, peer4);
	ASSERT_TRUE(packet.setCCSData(raw.data(), raw.size(), peer6, localPort));
	checkPeer(packet, peer6);
	const unsigned char link[] = {5, 0, 24, 0, 1};
	ASSERT_TRUE(packet.setDPlusData(link, sizeof(link), peer4, localPort));
	checkPeer(packet, peer4);
	EXPECT_EQ(packet.getType(), CT_LINK1);
}

TEST(ControlEndpoints, DCSPollBothDirections)
{
	for (auto direction : {DIR_INCOMING, DIR_OUTGOING}) {
		CPollData poll("F5ZEE  B", "DCS999 A", direction, peer6, localPort);
		std::array<unsigned char, 22> raw{}, other{};
		auto size = poll.getDCSData(raw.data(), raw.size());
		ASSERT_EQ(size, direction == DIR_OUTGOING ? 17U : 22U);
		poll.setDestination(peer4);
		ASSERT_EQ(poll.getDCSData(other.data(), other.size()), size);
		EXPECT_EQ(raw, other);
		CPollData decoded;
		ASSERT_TRUE(decoded.setDCSData(raw.data(), size, peer6, localPort));
		checkPeer(decoded, peer6);
		EXPECT_EQ(decoded.getData1(), poll.getData1());
		EXPECT_EQ(decoded.getData2(), poll.getData2());
		EXPECT_NE(decoded.getDirection(), direction);
		EXPECT_FALSE(decoded.setDCSData(raw.data(), 16U, peer4, 1U));
		checkPeer(decoded, peer6);
	}
}

TEST(ControlEndpoints, FixedWidthPolls)
{
	CPollData poll;
	std::array<unsigned char, 25> raw;
	raw.fill('A');
	ASSERT_TRUE(poll.setCCSData(raw.data(), raw.size(), peer6, localPort));
	checkPeer(poll, peer6);
	EXPECT_EQ(poll.getData1(), std::string(25, 'A'));
	ASSERT_TRUE(poll.setDExtraData(raw.data(), 9U, peer4, localPort));
	checkPeer(poll, peer4);
	EXPECT_EQ(poll.getData1(), std::string(8, 'A'));
	ASSERT_TRUE(poll.setDPlusData(raw.data(), 3U, peer6, localPort));
	checkPeer(poll, peer6);
}

TEST(ControlEndpoints, CCSMessage)
{
	CCCSData data;
	const unsigned char message[20] = "DTMF_CALL:F5ZEE  B";
	ASSERT_TRUE(data.setCCSData(message, sizeof(message), peer6, localPort));
	EXPECT_EQ(data.getType(), CT_DTMFFOUND);
	EXPECT_EQ(data.getRemote(), "F5ZEE  B");
	checkPeer(data, peer6);
	const auto copy = data;
	data.setDestination(in_addr{htonl(0xC0000201U)}, peer4.getPort());
	checkPeer(data, peer4);
	checkPeer(copy, peer6);
}
}
