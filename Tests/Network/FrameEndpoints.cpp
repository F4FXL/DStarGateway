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

#include "G2ProtocolHandler.h"
#include "DCSProtocolHandler.h"
#include "DExtraProtocolHandler.h"
#include "CCSProtocolHandler.h"
#include <gtest/gtest.h>
#include <array>
#include <memory>

namespace {
const CIPEndpoint peer4(CIPAddress("192.0.2.1"), 40000U);
const CIPEndpoint peer6(CIPAddress("fe80::1%1"), 40001U);
constexpr unsigned int localPort = 30051U;

template<class Frame>
void checkFrame(const Frame& frame, const CIPEndpoint& peer, unsigned int local)
{
	EXPECT_EQ(frame.getDestination(), peer) << "The frame should retain the complete peer endpoint.";
	EXPECT_EQ(frame.getYourPort(), peer.getPort()) << "The remote port should match the destination.";
	EXPECT_EQ(frame.getMyPort(), local) << "The frame should report the local port of the latest decoder.";
}

template<class Frame>
void checkDestinations()
{
	Frame frame;
	for (const auto& peer : {peer4, peer6, CIPEndpoint(), peer4}) {
		frame.setDestination(peer);
		checkFrame(frame, peer, 0U);
	}
}

TEST(FrameEndpoints, ChangeDestinationFamily)
{
	ASSERT_TRUE(peer6.getAddress().isIPv6()) << "The scoped test peer should parse as IPv6.";
	checkDestinations<CHeaderData>();
	checkDestinations<CAMBEData>();
}

TEST(FrameEndpoints, EmbeddedHeadersAndCopies)
{
	unsigned char raw[100] = {};
	CAMBEData audio;
	ASSERT_TRUE(audio.setDCSData(raw, sizeof(raw), peer6, localPort))
		<< "DCS should decode the IPv6 voice frame and embedded header.";
	CAMBEData copy(audio);
	CAMBEData assigned;
	assigned = audio;
	ASSERT_TRUE(audio.setCCSData(raw, sizeof(raw), peer4, 12345U))
		<< "Reusing the frame should accept an IPv4 CCS sender.";
	checkFrame(audio, peer4, 12345U);
	checkFrame(audio.getHeader(), peer4, 12345U);
	for (auto* saved : {&copy, &assigned}) {
		checkFrame(*saved, peer6, localPort);
		checkFrame(saved->getHeader(), peer6, localPort);
	}
	ASSERT_TRUE(audio.setCCSData(raw, sizeof(raw), peer6, localPort))
		<< "CCS should also accept a scoped IPv6 sender.";
	checkFrame(audio, peer6, localPort);
	checkFrame(audio.getHeader(), peer6, localPort);
}

TEST(FrameEndpoints, DecodeAndReuse)
{
	unsigned char raw[100] = {0x3A, 0x80};
	CHeaderData header;
	CAMBEData audio;
	ASSERT_TRUE(header.setDPlusData(raw, sizeof(raw), false, peer6, localPort))
		<< "DPlus should decode the IPv6 header.";
	raw[0] = 0x1D;
	ASSERT_TRUE(audio.setDPlusData(raw, sizeof(raw), peer6, localPort))
		<< "DPlus should decode the IPv6 voice frame.";
	checkFrame(header, peer6, localPort);
	checkFrame(audio, peer6, localPort);

	ASSERT_TRUE(header.setHBRepeaterData(raw, sizeof(raw), false, peer4))
		<< "Homebrew should decode the IPv4 header after DPlus.";
	ASSERT_TRUE(audio.setHBRepeaterData(raw, sizeof(raw), peer4))
		<< "Homebrew should decode the IPv4 voice frame after DPlus.";
	checkFrame(header, peer4, 0U);
	checkFrame(audio, peer4, 0U);

	ASSERT_TRUE(header.setDExtraData(raw, sizeof(raw), false, peer6, localPort))
		<< "DExtra should decode the IPv6 header.";
	ASSERT_TRUE(audio.setDExtraData(raw, sizeof(raw), peer6, localPort))
		<< "DExtra should decode the IPv6 voice frame.";
	checkFrame(header, peer6, localPort);
	checkFrame(audio, peer6, localPort);

	ASSERT_TRUE(header.setIcomRepeaterData(raw, sizeof(raw), false, peer4))
		<< "Icom should decode the IPv4 header after DExtra.";
	ASSERT_TRUE(audio.setIcomRepeaterData(raw, sizeof(raw), peer4))
		<< "Icom should decode the IPv4 voice frame after DExtra.";
	checkFrame(header, peer4, 0U);
	checkFrame(audio, peer4, 0U);
}

TEST(FrameEndpoints, G2WireFormatAndSender)
{
	CUDPReaderWriter socket;
	CG2ProtocolHandler handler(&socket, peer6, 100U);
	std::array<unsigned char, 100> first{}, second{};
	CHeaderData header;
	header.setId(123U);
	header.setDestination(peer4);
	ASSERT_EQ(header.getG2Data(first.data(), first.size(), true), 56U)
		<< "The IPv4 G2 header should occupy 56 bytes.";
	header.setDestination(peer6);
	ASSERT_EQ(header.getG2Data(second.data(), second.size(), true), 56U)
		<< "The IPv6 G2 header should occupy 56 bytes.";
	EXPECT_EQ(first, second) << "Changing the destination should leave the G2 header bytes unchanged.";
	handler.setBuffer(first.data(), 56);
	std::unique_ptr<CHeaderData> receivedHeader(handler.readHeader());
	ASSERT_TRUE(receivedHeader) << "The G2 handler should return the decoded header.";
	checkFrame(*receivedHeader, peer6, 0U);

	CAMBEData audio;
	unsigned char payload[DV_FRAME_LENGTH_BYTES] = {0x42};
	audio.setData(payload, sizeof(payload));
	audio.setDestination(peer4);
	audio.setSeq(1U);
	ASSERT_EQ(audio.getG2Data(first.data(), first.size()), 27U)
		<< "The IPv4 G2 voice frame should occupy 27 bytes.";
	audio.setDestination(peer6);
	ASSERT_EQ(audio.getG2Data(second.data(), second.size()), 27U)
		<< "The IPv6 G2 voice frame should occupy 27 bytes.";
	EXPECT_EQ(first, second) << "Changing the destination should leave the G2 voice bytes unchanged.";
	handler.setBuffer(first.data(), 27);
	std::unique_ptr<CAMBEData> receivedAudio(handler.readAMBE());
	ASSERT_TRUE(receivedAudio) << "The G2 handler should return the decoded voice frame.";
	checkFrame(*receivedAudio, peer6, 0U);
}

TEST(FrameEndpoints, G2ChecksCapacityBeforeCopy)
{
	CUDPReaderWriter socket;
	CG2ProtocolHandler handler(&socket, peer6, 56U);
	unsigned char raw[57U]{};
	CHeaderData header;
	ASSERT_EQ(56U, header.getG2Data(raw, sizeof(raw), true)) << "Build a complete G2 header.";
	EXPECT_TRUE(handler.setBuffer(nullptr, 56)) << "Skip a missing source buffer.";
	for (int length : {-1, 0, 3, 26, 55, 57}) {
		EXPECT_TRUE(handler.setBuffer(raw, length)) << "Skip an invalid length of " << length;
		EXPECT_EQ(GT_NONE, handler.getType()) << "Invalid data must not expose a frame.";
	}
	EXPECT_FALSE(handler.setBuffer(raw, 56)) << "An exact fit should stop the read loop.";
	EXPECT_EQ(GT_HEADER, handler.getType()) << "A valid header remains readable after rejected input.";
}

TEST(FrameEndpoints, RejectFailedConnectSerialization)
{
	CUDPReaderWriter receiver("127.0.0.1", 0U);
	ASSERT_TRUE(receiver.open()) << "Use a real UDP destination so a socket failure cannot mask an empty write.";
	const CIPEndpoint target(CIPAddress("127.0.0.1"), receiver.getPort());
	CDCSProtocolHandler dcs(0U, "127.0.0.1");
	CDExtraProtocolHandler dextra(0U, "127.0.0.1");
	CCCSProtocolHandler ccs(0U, "127.0.0.1");
	ASSERT_TRUE(dcs.open() && dextra.open() && ccs.open()) << "Open the three sending sockets.";

	CConnectData incomplete("F5ZEE", "XRF208 C", CT_LINK1, target);
	EXPECT_FALSE(dcs.writeConnect(incomplete)) << "DCS requires a module letter.";
	EXPECT_FALSE(dextra.writeConnect(incomplete)) << "DExtra must skip both copies on failure.";
	EXPECT_FALSE(ccs.writeConnect(incomplete)) << "CCS must propagate the serialization failure.";

	CConnectData valid("F5ZEE  B", "DCS208 C", CT_ACK, target);
	ASSERT_TRUE(dcs.writeConnect(valid)) << "A later valid reply should still be sent.";
	unsigned char raw[20U]{};
	CIPEndpoint sender;
	EXPECT_EQ(14, receiver.read(raw, sizeof(raw), sender)) << "The first datagram must be the valid ACK.";
}

TEST(FrameEndpoints, EmptyBindDoesNotEnableIPv4)
{
	CDCSProtocolHandler handler(0U, "", "");
	EXPECT_FALSE(handler.open()) << "Two empty bind addresses should not enable IPv4 implicitly.";
}
}
