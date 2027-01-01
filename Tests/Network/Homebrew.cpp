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

#include "HBRepeaterProtocolHandler.h"
#include <gtest/gtest.h>
#include <array>
#include <chrono>
#include <cstring>
#include <memory>
#include <thread>

namespace {
class Homebrew : public ::testing::TestWithParam<bool> {
protected:
	const std::string host = GetParam() ? "::1" : "127.0.0.1";
	CHBRepeaterProtocolHandler gateway{host, 0U};
	CUDPReaderWriter controller{host, 0U};
	CIPEndpoint local, remote;
	unsigned char packet[CDDData::MAX_HB_LENGTH + 1U]{};

	void SetUp() override
	{
		if (!controller.open()) {
			if (GetParam())
				GTEST_SKIP() << "IPv6 loopback is unavailable.";
			FAIL() << "The simulated IPv4 controller should bind.";
		}
		ASSERT_TRUE(gateway.open()) << "Homebrew should bind on " << host;
		local = CIPEndpoint(CIPAddress(host), gateway.getPort());
		remote = CIPEndpoint(CIPAddress(host), controller.getPort());
	}

	REPEATER_TYPE next()
	{
		for (int i = 0; i < 100; ++i) {
			auto type = gateway.read();
			if (type != RT_NONE)
				return type;
			std::this_thread::sleep_for(std::chrono::milliseconds(2));
		}
		return RT_NONE;
	}

	int receive()
	{
		CIPEndpoint sender;
		for (int i = 0; i < 100; ++i) {
			const int size = controller.read(packet, sizeof(packet), sender);
			if (size != 0) {
				EXPECT_EQ(sender, local) << "The response must use the Homebrew bind address and port.";
				return size;
			}
			std::this_thread::sleep_for(std::chrono::milliseconds(2));
		}
		return 0;
	}
};

TEST_P(Homebrew, PollKeepsBothPorts)
{
	const unsigned char poll[] = "DSRP\x0A" "F5ZEE\0extra";
	ASSERT_TRUE(controller.write(poll, sizeof(poll), local)) << "Send a NUL-terminated poll.";
	ASSERT_EQ(next(), RT_POLL) << "The gateway should identify the poll.";
	std::unique_ptr<CPollData> first(gateway.readPoll());
	ASSERT_TRUE(first) << "The poll should decode.";
	EXPECT_EQ(first->getData1(), "F5ZEE") << "Ignore padding after the first NUL.";
	EXPECT_EQ(first->getDestination(), remote) << "The sender should include the source UDP port.";
	EXPECT_EQ(first->getMyPort(), gateway.getPort()) << "Keep the local UDP port separately.";

	CUDPReaderWriter other(host, 0U);
	ASSERT_TRUE(other.open()) << "A second module should bind on the same host.";
	const unsigned char shortPoll[] = "DSRP\x0A" "HB";
	ASSERT_TRUE(other.write(shortPoll, sizeof(shortPoll) - 1U, local)) << "Send a poll without a trailing NUL.";
	ASSERT_EQ(next(), RT_POLL) << "The shared socket should receive the other module.";
	std::unique_ptr<CPollData> second(gateway.readPoll());
	ASSERT_TRUE(second) << "An unterminated poll should decode.";
	EXPECT_EQ(second->getData1(), "HB") << "Do not append stale bytes from the previous datagram.";
	EXPECT_EQ(second->getDestination(), CIPEndpoint(CIPAddress(host), other.getPort()))
		<< "Two modules on one host must retain distinct endpoints.";
}

TEST_P(Homebrew, HeaderAndVoice)
{
	CHeaderData header;
	header.setRptCall1("F5ZEE  B");
	header.setId(0x1234U);
	header.setDestination(remote);
	ASSERT_TRUE(gateway.writeHeader(header)) << "Send a header to the controller.";
	ASSERT_EQ(receive(), 49) << "The DSRP header should occupy 49 bytes.";
	ASSERT_EQ(packet[4], 0x20U) << "The outgoing packet must be a regular header.";
	for (bool busy : {false, true}) {
		packet[4] = busy ? 0x22U : 0x20U;
		ASSERT_TRUE(controller.write(packet, 49U, local)) << "Return the header over UDP.";
		ASSERT_EQ(next(), busy ? RT_BUSY_HEADER : RT_HEADER) << "Keep the normal and busy paths distinct.";
		std::unique_ptr<CHeaderData> received(busy ? gateway.readBusyHeader() : gateway.readHeader());
		ASSERT_TRUE(received) << "The header checksum should validate.";
		EXPECT_EQ(received->getDestination(), remote) << "Both header types should retain the sender.";
		EXPECT_EQ(received->getRptCall1(), "F5ZEE  B") << "The module callsign must survive transport.";
	}

	CAMBEData voice;
	voice.setDestination(remote);
	voice.setId(0x1234U);
	voice.setSeq(3U);
	ASSERT_TRUE(gateway.writeAMBE(voice)) << "Send a voice frame.";
	ASSERT_EQ(receive(), 21) << "The DSRP voice frame should occupy 21 bytes.";
	ASSERT_EQ(packet[4], 0x21U) << "The outgoing voice frame should use the normal type.";
	for (bool busy : {false, true}) {
		packet[4] = busy ? 0x23U : 0x21U;
		ASSERT_TRUE(controller.write(packet, 21U, local)) << "Return the voice frame.";
		ASSERT_EQ(next(), busy ? RT_BUSY_AMBE : RT_AMBE) << "Dispatch voice by the DSRP type.";
		std::unique_ptr<CAMBEData> received(busy ? gateway.readBusyAMBE() : gateway.readAMBE());
		ASSERT_TRUE(received) << "Voice data should decode.";
		EXPECT_EQ(received->getDestination(), remote) << "Both voice paths should retain the sender.";
		EXPECT_EQ(received->getId(), 0x1234U) << "The stream ID should survive transport.";
	}
}

TEST_P(Homebrew, DigitalData)
{
	std::array<unsigned char, CDDData::MAX_FRAME_LENGTH> payload{}, result{};
	for (unsigned int i = 0; i < payload.size(); ++i)
		payload[i] = static_cast<unsigned char>(i);
	CDDData frame;
	frame.setDestination(remote);
	frame.setRptCall1("F5ZEE  A");
	frame.setEthernetFrame(payload.data(), payload.size());
	ASSERT_TRUE(gateway.writeDD(frame)) << "Send a maximum-size DD frame.";
	ASSERT_EQ(receive(), int(CDDData::MAX_HB_LENGTH)) << "The full Ethernet payload should reach the controller.";
	ASSERT_EQ(packet[4], 0x24U) << "The outgoing packet should use the DD type.";
	ASSERT_TRUE(controller.write(packet, CDDData::MAX_HB_LENGTH, local)) << "Return the entire DD frame.";
	ASSERT_EQ(next(), RT_DD) << "A full-size DD frame should be accepted.";
	std::unique_ptr<CDDData> received(gateway.readDD());
	ASSERT_TRUE(received) << "DD decoding should succeed.";
	EXPECT_EQ(received->getDestination(), remote) << "DD should retain its UDP sender.";
	ASSERT_EQ(received->getEthernetFrame(result.data(), result.size()), payload.size()) << "No truncation at 255 bytes.";
	EXPECT_EQ(result, payload) << "All binary Ethernet bytes should survive.";
}

TEST_P(Homebrew, TextAndStatus)
{
	CTextData text("Ready", remote);
	ASSERT_TRUE(gateway.writeText(text)) << "Temporary text should reach the configured peer.";
	ASSERT_EQ(receive(), 25) << "Temporary text should occupy 25 bytes.";
	EXPECT_EQ(packet[4], 1U) << "The temporary flag should be set.";
	CTextData link(LS_LINKED_DCS, "XLX208 C", "Linked", remote);
	ASSERT_TRUE(gateway.writeText(link)) << "Send permanent link text.";
	ASSERT_EQ(receive(), 34) << "Permanent text includes link status and reflector.";
	EXPECT_EQ(std::string(packet + 26, packet + 34), "XLX208 C") << "Preserve the reflector name.";
	CStatusData status("Ready", 2U);
	status.setDestination(remote);
	ASSERT_TRUE(gateway.writeStatus(status)) << "Send module status.";
	ASSERT_EQ(receive(), 26) << "Status should occupy 26 bytes.";
	EXPECT_EQ(packet[5], 2U) << "Preserve the status index.";
	status.setDestination(CIPEndpoint(CIPAddress(GetParam() ? "127.0.0.1" : "::1"), remote.getPort()));
	EXPECT_FALSE(gateway.writeStatus(status)) << "A single-family controller cannot send to the other family.";
}

TEST_P(Homebrew, RejectsInvalidLengths)
{
	std::memcpy(packet, "DSRP", 4U);
	ASSERT_TRUE(controller.write(packet, 4U, local)) << "Send an incomplete prefix.";
	for (auto type : {0x0AU, 0x20U, 0x21U, 0x22U, 0x23U, 0x24U}) {
		packet[4] = type;
		ASSERT_TRUE(controller.write(packet, 5U, local)) << "Send only the packet type.";
	}
	ASSERT_TRUE(controller.write(packet, sizeof(packet), local)) << "Send an oversized DD frame.";
	const unsigned char valid[] = "DSRP\x0A" "ok";
	ASSERT_TRUE(controller.write(valid, sizeof(valid), local)) << "Queue a valid poll afterwards.";
	ASSERT_EQ(next(), RT_POLL) << "Skip invalid datagrams and dispatch the next valid packet.";
	std::unique_ptr<CPollData> poll(gateway.readPoll());
	ASSERT_TRUE(poll) << "The next poll should decode.";
	EXPECT_EQ("ok", poll->getData1()) << "A prefix without a poll payload must be skipped.";
}

INSTANTIATE_TEST_SUITE_P(Loopback, Homebrew, ::testing::Bool(),
	[](const ::testing::TestParamInfo<bool>& p) { return p.param ? "IPv6" : "IPv4"; });
}
