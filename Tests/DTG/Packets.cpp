/*
 *   Copyright (c) 2026 by Geoffrey Merck F4FXL / KC3FRA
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

#include "DTGPacket.h"
#include "AMBEData.h"
#include "HeaderData.h"
#include <gtest/gtest.h>
#include <algorithm>
#include <array>
#include <string>

namespace {
const std::string module = "F5ZEE  C";

std::string bytes(const CDTGPacket& packet)
{
	return std::string(reinterpret_cast<const char*>(packet.getData()), packet.getLength());
}

bool receive(CDTGPacket& packet, const std::string& data)
{
	return packet.setData(reinterpret_cast<const unsigned char*>(data.data()), data.size(), module);
}

TEST(DTGPacket, Login)
{
	CDTGPacket packet;
	ASSERT_TRUE(packet.setConnect(module, "DGW"));
	EXPECT_EQ("DTG\x01" "F5ZEE  C\x01" "DGW             ", bytes(packet))
		<< "CONNECT must carry version 1 and a space-padded software name.";
	ASSERT_TRUE(packet.setConnect(module, "0123456789abcdef-more"));
	EXPECT_EQ("0123456789abcdef", bytes(packet).substr(13U)) << "The software field is exactly 16 bytes.";

	std::array<unsigned char, 16U> nonce{};
	const std::string challenge = "DTG\x02" "F5ZEE  C" + std::string(15U, '\0') + "\xff";
	ASSERT_TRUE(receive(packet, challenge));
	ASSERT_TRUE(packet.getChallenge(nonce)) << "CHALLENGE carries a binary nonce, including embedded zeros.";
	EXPECT_EQ(0U, nonce.front());
	EXPECT_EQ(0xFFU, nonce.back());

	std::array<unsigned char, 32U> mac{};
	mac[0] = 0x80U;
	mac[31] = 0xFFU;
	ASSERT_TRUE(packet.setAuth(module, mac));
	EXPECT_EQ("DTG\x03" "F5ZEE  C\x80" + std::string(30U, '\0') + "\xff", bytes(packet))
		<< "AUTH must transport all 32 bytes of the caller-supplied MAC.";
	EXPECT_FALSE(packet.getChallenge(nonce)) << "A reused packet must not return an old nonce.";
}

TEST(DTGPacket, SessionControl)
{
	CDTGPacket packet;
	for (const auto type : {DTG_POLL, DTG_DISCONNECT, DTG_DISC_ACK}) {
		ASSERT_TRUE(packet.setControl(module, type));
		ASSERT_EQ(12U, packet.getLength()) << "Control packets have no payload.";
		ASSERT_TRUE(receive(packet, bytes(packet))) << "Both peers can send these control packets.";
		EXPECT_EQ(type, packet.getType());
	}
	EXPECT_FALSE(packet.setControl(module, DTG_ACK)) << "Only the server sends a login ACK.";
	ASSERT_TRUE(receive(packet, "DTG\x04" "F5ZEE  C"));
	EXPECT_EQ(DTG_ACK, packet.getType());
	ASSERT_TRUE(receive(packet, "DTG\x05" "F5ZEE  C\x03"));
	EXPECT_EQ(3U, packet.getReason()) << "Preserve the server's NAK reason for the session handler.";
	ASSERT_TRUE(receive(packet, "DTG\x20" "F5ZEE  CTG 208\n             "));
	EXPECT_EQ("TG 208              ", packet.getText()) << "Display text must be printable and 20 characters wide.";
}

TEST(DTGPacket, StationInfo)
{
	TDTGInfo info;
	info.type = "REPEATER";
	info.version = "DGW";
	info.watchdog = "icom_rp2c";
	info.frequency = 434.4875;
	info.offset = -1.6;
	info.range = 20.0;
	info.agl = 15.0;
	info.latitude = 41.1234;
	info.longitude = 16.5678;
	info.description1 = "12345678901234567890overflow";
	info.description2 = "TEST";
	info.url = "https://example.org";
	CDTGPacket packet;
	ASSERT_TRUE(packet.setInfo(module, info));
	const std::string data = bytes(packet);
	ASSERT_EQ(244U, data.size());
	EXPECT_EQ("DTG\x09" "F5ZEE  CREPEATER    ", data.substr(0U, 24U));
	EXPECT_EQ("DGW", data.substr(24U, 3U));
	EXPECT_EQ("icom_rp2c", data.substr(56U, 9U));
	EXPECT_EQ("00434.48750-001.60000020.000015.0+41.12340+016.56780", data.substr(88U, 52U))
		<< "Numeric fields must keep their signs, zero padding and decimal points.";
	EXPECT_EQ("12345678901234567890TEST                ", data.substr(140U, 40U))
		<< "A long description must not overwrite the next field.";
	EXPECT_EQ(info.url + std::string(64U - info.url.size(), ' '), data.substr(180U));
	info.range = 1234.0;
	ASSERT_TRUE(packet.setInfo(module, info));
	EXPECT_EQ("      0015.0", bytes(packet).substr(109U, 12U)) << "Blank an overflowing number without shifting the next field.";
}

TEST(DTGPacket, VoiceWireFormat)
{
	CHeaderData header;
	header.setId(0x1234U);
	header.setFlags(0U, 1U, 2U);
	header.setRepeaters("F5ZEE  C", "F5ZEE  G");
	header.setYourCall("208");
	header.setMyCall1("KC3FRA");
	header.setMyCall2("TEST");
	CAMBEData frame;
	frame.setId(0x1234U);
	frame.setSeq(20U);
	frame.setEnd(true);
	const unsigned char audio[] = {0U, 1U, 2U, 3U, 4U, 5U, 6U, 7U, 8U, 0x55U, 0x2DU, 0x16U};
	frame.setData(audio, sizeof(audio));

	// Independent wire image, including the radio header CRC (DB B2) and slow data.
	const unsigned char wire[] = "DTG\x10" "F5ZEE  C\x12\x34\x54\x00\x01\x02"
		"F5ZEE  GF5ZEE  C208     KC3FRA  TEST\xDB\xB2\x00\x01\x02\x03\x04\x05\x06\x07\x08\x55\x2D\x16";
	CDTGPacket packet;
	ASSERT_TRUE(packet.setVoice(module, header, frame));
	ASSERT_EQ(68U, packet.getLength());
	EXPECT_TRUE(std::equal(wire, wire + 68U, packet.getData())) << "VOICE must preserve YOUR, flags, CRC and all 12 DV bytes.";

	ASSERT_TRUE(packet.setData(wire, sizeof(wire) - 1U, module));
	CHeaderData received;
	CAMBEData decoded;
	ASSERT_TRUE(packet.getVoice(received, decoded));
	EXPECT_EQ(0x1234U, received.getId()) << "Stream IDs use network byte order.";
	EXPECT_EQ(received.getId(), decoded.getId());
	EXPECT_EQ("208     ", received.getYourCall());
	EXPECT_EQ("KC3FRA  ", received.getMyCall1());
	EXPECT_EQ(2U, received.getFlag3());
	EXPECT_EQ(20U, decoded.getSeq());
	EXPECT_TRUE(decoded.isEnd());
	unsigned char result[12U];
	decoded.getData(result, sizeof(result));
	EXPECT_TRUE(std::equal(audio, audio + sizeof(audio), result)) << "AMBE and slow data must survive decoding.";

	frame.setEnd(false);
	frame.setSeq(0U);
	ASSERT_TRUE(packet.setVoice(module, header, frame));
	ASSERT_TRUE(packet.getVoice(received, decoded));
	EXPECT_FALSE(decoded.isEnd()) << "A reused frame must not retain the previous end bit.";
	frame.setId(7U);
	EXPECT_FALSE(packet.setVoice(module, header, frame)) << "Never attach another stream's header.";
}

TEST(DTGPacket, RejectMalformedPackets)
{
	CDTGPacket packet;
	EXPECT_FALSE(packet.setConnect("F5ZEE", "DGW")) << "The module letter and callsign padding are required.";
	EXPECT_FALSE(packet.setData(nullptr, 12U, module));
	EXPECT_FALSE(receive(packet, "BAD\x04" "F5ZEE  C")) << "Check the protocol signature.";
	EXPECT_FALSE(receive(packet, "DTG\x04" "F5ZEE  B")) << "An ACK for another module cannot establish this session.";
	EXPECT_FALSE(receive(packet, "DTG\x30" "F5ZEE  C")) << "Ignore reserved packet types.";
	EXPECT_FALSE(receive(packet, "DTG\x01" "F5ZEE  C" + std::string(17U, ' '))) << "Never accept a reflected CONNECT.";

	std::string voice = "DTG\x10" "F5ZEE  C" + std::string(56U, '\0');
	EXPECT_FALSE(receive(packet, voice)) << "Stream zero is reserved.";
	voice[13U] = 1;
	for (unsigned int size = 0U; size < 68U; ++size)
		EXPECT_FALSE(receive(packet, voice.substr(0U, size))) << "Reject truncated VOICE at length " << size;
	EXPECT_FALSE(receive(packet, voice + " ")) << "Reject oversized datagrams.";
	ASSERT_TRUE(receive(packet, voice)) << "The receiver may ignore the radio CRC.";
	for (unsigned char seq : {21U, 0x20U, 0x55U, 0x80U}) {
		voice[14U] = seq;
		EXPECT_FALSE(receive(packet, voice)) << "Reject invalid sequence numbers and reserved bits.";
		EXPECT_EQ(DTG_NONE, packet.getType()) << "A rejected datagram must invalidate the previous packet.";
	}
}
}
