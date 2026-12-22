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
	EXPECT_EQ(frame.getDestination(), peer);
	EXPECT_EQ(frame.getYourPort(), peer.getPort());
	EXPECT_EQ(frame.getMyPort(), local);
}

template<class Frame>
void checkLegacy()
{
	Frame frame;
	in_addr address{htonl(0xC0000201U)};
	frame.setDestination(address, peer4.getPort());
	checkFrame(frame, peer4, 0U);
	EXPECT_EQ(frame.getYourAddress().s_addr, address.s_addr);
	frame.setDestination(peer6);
	EXPECT_EQ(frame.getYourAddress().s_addr, INADDR_NONE);
	frame.setDestination(address, 65536U);
	EXPECT_FALSE(frame.getDestination().getAddress().isValid());
}

TEST(FrameEndpoints, LegacyIPv4)
{
	ASSERT_TRUE(peer6.getAddress().isIPv6());
	checkLegacy<CHeaderData>();
	checkLegacy<CAMBEData>();
}

TEST(FrameEndpoints, EmbeddedHeadersAndCopies)
{
	unsigned char raw[100] = {};
	CAMBEData audio;
	ASSERT_TRUE(audio.setDCSData(raw, sizeof(raw), peer6, localPort));
	CAMBEData copy(audio);
	CAMBEData assigned;
	assigned = audio;
	ASSERT_TRUE(audio.setCCSData(raw, sizeof(raw), peer4, 12345U));
	checkFrame(audio, peer4, 12345U);
	checkFrame(audio.getHeader(), peer4, 12345U);
	for (auto* saved : {&copy, &assigned}) {
		checkFrame(*saved, peer6, localPort);
		checkFrame(saved->getHeader(), peer6, localPort);
	}
	ASSERT_TRUE(audio.setCCSData(raw, sizeof(raw), peer6, localPort));
	checkFrame(audio, peer6, localPort);
	checkFrame(audio.getHeader(), peer6, localPort);
}

TEST(FrameEndpoints, DecodeAndReuse)
{
	unsigned char raw[100] = {0x3A, 0x80};
	CHeaderData header;
	CAMBEData audio;
	ASSERT_TRUE(header.setDPlusData(raw, sizeof(raw), false, peer6, localPort));
	raw[0] = 0x1D;
	ASSERT_TRUE(audio.setDPlusData(raw, sizeof(raw), peer6, localPort));
	checkFrame(header, peer6, localPort);
	checkFrame(audio, peer6, localPort);

	ASSERT_TRUE(header.setHBRepeaterData(raw, sizeof(raw), false, peer4));
	ASSERT_TRUE(audio.setHBRepeaterData(raw, sizeof(raw), peer4));
	checkFrame(header, peer4, 0U);
	checkFrame(audio, peer4, 0U);

	ASSERT_TRUE(header.setDExtraData(raw, sizeof(raw), false, peer6, localPort));
	ASSERT_TRUE(audio.setDExtraData(raw, sizeof(raw), peer6, localPort));
	checkFrame(header, peer6, localPort);
	checkFrame(audio, peer6, localPort);

	ASSERT_TRUE(header.setIcomRepeaterData(raw, sizeof(raw), false, peer4));
	ASSERT_TRUE(audio.setIcomRepeaterData(raw, sizeof(raw), peer4));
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
	ASSERT_EQ(header.getG2Data(first.data(), first.size(), true), 56U);
	header.setDestination(peer6);
	ASSERT_EQ(header.getG2Data(second.data(), second.size(), true), 56U);
	EXPECT_EQ(first, second);
	handler.setBuffer(first.data(), 56);
	std::unique_ptr<CHeaderData> receivedHeader(handler.readHeader());
	ASSERT_TRUE(receivedHeader);
	checkFrame(*receivedHeader, peer6, 0U);

	CAMBEData audio;
	unsigned char payload[DV_FRAME_LENGTH_BYTES] = {0x42};
	audio.setData(payload, sizeof(payload));
	audio.setDestination(peer4);
	audio.setSeq(1U);
	ASSERT_EQ(audio.getG2Data(first.data(), first.size()), 27U);
	audio.setDestination(peer6);
	ASSERT_EQ(audio.getG2Data(second.data(), second.size()), 27U);
	EXPECT_EQ(first, second);
	handler.setBuffer(first.data(), 27);
	std::unique_ptr<CAMBEData> receivedAudio(handler.readAMBE());
	ASSERT_TRUE(receivedAudio);
	checkFrame(*receivedAudio, peer6, 0U);
}

TEST(FrameEndpoints, EmptyBindDoesNotEnableIPv4)
{
	CDCSProtocolHandler handler(0U, "", "");
	EXPECT_FALSE(handler.open());
}
}
