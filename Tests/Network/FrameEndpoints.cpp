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
	EXPECT_EQ(frame.getYourPort(), peer.getPort()) << "The legacy port getter should report the remote port.";
	EXPECT_EQ(frame.getMyPort(), local) << "The frame should report the local port of the latest decoder.";
}

template<class Frame>
void checkLegacy()
{
	Frame frame;
	in_addr address{htonl(0xC0000201U)};
	frame.setDestination(address, peer4.getPort());
	checkFrame(frame, peer4, 0U);
	EXPECT_EQ(frame.getYourAddress().s_addr, address.s_addr)
		<< "IPv4 conversion should preserve network byte order.";
	frame.setDestination(peer6);
	EXPECT_EQ(frame.getYourAddress().s_addr, INADDR_NONE)
		<< "An IPv6 peer should yield INADDR_NONE through the IPv4 getter.";
	frame.setDestination(address, 65536U);
	EXPECT_FALSE(frame.getDestination().getAddress().isValid())
		<< "Port 65536 should invalidate the destination instead of wrapping.";
}

TEST(FrameEndpoints, LegacyIPv4)
{
	ASSERT_TRUE(peer6.getAddress().isIPv6()) << "The scoped test peer should parse as IPv6.";
	checkLegacy<CHeaderData>();
	checkLegacy<CAMBEData>();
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

TEST(FrameEndpoints, EmptyBindDoesNotEnableIPv4)
{
	CDCSProtocolHandler handler(0U, "", "");
	EXPECT_FALSE(handler.open()) << "Two empty bind addresses should not enable IPv4 implicitly.";
}
}
