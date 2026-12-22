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
	EXPECT_EQ(frame.getDestination(), peer) << "The control frame should retain the remote address and port.";
	EXPECT_EQ(frame.getYourPort(), peer.getPort()) << "The compatibility getter should return the remote port.";
	EXPECT_EQ(frame.getMyPort(), localPort) << "The local port should remain independent of the remote port.";
	EXPECT_EQ(frame.getYourAddress().s_addr, peer == peer4 ? htonl(0xC0000201U) : INADDR_NONE)
		<< "The legacy address should preserve IPv4 or return INADDR_NONE for IPv6.";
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
	ASSERT_EQ(reply.getDExtraData(raw.data(), raw.size()), 14U) << "A DExtra ACK should occupy 14 bytes over IPv6.";
	reply.setDestination(peer4);
	ASSERT_EQ(reply.getDExtraData(other.data(), other.size()), 14U)
		<< "A DExtra ACK should occupy 14 bytes over IPv4.";
	EXPECT_EQ(raw, other) << "Changing IP family should leave the DExtra ACK bytes unchanged.";

	CConnectData packet;
	ASSERT_TRUE(packet.setDExtraData(raw.data(), raw.size(), peer6, localPort))
		<< "DExtra should decode the IPv6 acknowledgement.";
	checkPeer(packet, peer6);
	EXPECT_EQ(packet.getType(), CT_ACK) << "The DExtra response should be an ACK.";
	ASSERT_TRUE(packet.setDCSData(raw.data(), raw.size(), peer4, localPort))
		<< "DCS should decode the IPv4 acknowledgement.";
	checkPeer(packet, peer4);
	ASSERT_TRUE(packet.setCCSData(raw.data(), raw.size(), peer6, localPort))
		<< "CCS should decode the IPv6 acknowledgement.";
	checkPeer(packet, peer6);
	const unsigned char link[] = {5, 0, 24, 0, 1};
	ASSERT_TRUE(packet.setDPlusData(link, sizeof(link), peer4, localPort))
		<< "DPlus should decode the IPv4 link request.";
	checkPeer(packet, peer4);
	EXPECT_EQ(packet.getType(), CT_LINK1) << "The first DPlus handshake packet should be LINK1.";
}

TEST(ControlEndpoints, DCSPollBothDirections)
{
	for (auto direction : {DIR_INCOMING, DIR_OUTGOING}) {
		CPollData poll("F5ZEE  B", "DCS999 A", direction, peer6, localPort);
		std::array<unsigned char, 22> raw{}, other{};
		auto size = poll.getDCSData(raw.data(), raw.size());
		ASSERT_EQ(size, direction == DIR_OUTGOING ? 17U : 22U)
			<< "DCS polls should use 17 bytes outbound and 22 bytes inbound.";
		poll.setDestination(peer4);
		ASSERT_EQ(poll.getDCSData(other.data(), other.size()), size)
			<< "Changing IP family should preserve the poll length.";
		EXPECT_EQ(raw, other) << "IPv4 and IPv6 should produce identical DCS poll bytes.";
		CPollData decoded;
		ASSERT_TRUE(decoded.setDCSData(raw.data(), size, peer6, localPort))
			<< "DCS should decode a poll from the IPv6 peer.";
		checkPeer(decoded, peer6);
		EXPECT_EQ(decoded.getData1(), poll.getData1()) << "The first callsign should survive the poll round trip.";
		EXPECT_EQ(decoded.getData2(), poll.getData2()) << "The second callsign should retain its module letter.";
		EXPECT_NE(decoded.getDirection(), direction) << "The receiver should see the opposite poll direction.";
		EXPECT_FALSE(decoded.setDCSData(raw.data(), 16U, peer4, 1U)) << "A 16-byte DCS poll should be rejected.";
		checkPeer(decoded, peer6);
	}
}

TEST(ControlEndpoints, FixedWidthPolls)
{
	CPollData poll;
	std::array<unsigned char, 25> raw;
	raw.fill('A');
	ASSERT_TRUE(poll.setCCSData(raw.data(), raw.size(), peer6, localPort))
		<< "CCS should accept a full 25-byte field without a terminator.";
	checkPeer(poll, peer6);
	EXPECT_EQ(poll.getData1(), "AAAAAAAAAAAAAAAAAAAAAAAAA") << "CCS getData1() should return all 25 A characters.";
	ASSERT_TRUE(poll.setDExtraData(raw.data(), 9U, peer4, localPort))
		<< "DExtra should accept a nine-byte poll without a terminator.";
	checkPeer(poll, peer4);
	EXPECT_EQ(poll.getData1(), "AAAAAAAA")
		<< "DExtra getData1() should return AAAAAAAA and exclude the dongle flag.";
	ASSERT_TRUE(poll.setDPlusData(raw.data(), 3U, peer6, localPort)) << "DPlus should accept a three-byte poll.";
	checkPeer(poll, peer6);
}

TEST(ControlEndpoints, CCSMessage)
{
	CCCSData data;
	const unsigned char message[20] = "DTMF_CALL:F5ZEE  B";
	ASSERT_TRUE(data.setCCSData(message, sizeof(message), peer6, localPort))
		<< "CCS should decode the IPv6 DTMF response.";
	EXPECT_EQ(data.getType(), CT_DTMFFOUND) << "DTMF_CALL should identify a successful lookup.";
	EXPECT_EQ(data.getRemote(), "F5ZEE  B") << "The remote callsign should preserve its padding and module B.";
	checkPeer(data, peer6);
	const auto copy = data;
	data.setDestination(in_addr{htonl(0xC0000201U)}, peer4.getPort());
	checkPeer(data, peer4);
	checkPeer(copy, peer6);
}
}
