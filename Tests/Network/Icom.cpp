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

#include "IcomRepeaterProtocolHandler.h"
#include <gtest/gtest.h>
#include <chrono>
#include <cstring>
#include <memory>
#include <thread>

namespace {
using namespace std::chrono_literals;

class Icom : public ::testing::TestWithParam<bool> {
protected:
	const std::string host = GetParam() ? "::1" : "127.0.0.1";
	CUDPReaderWriter controller{host, 0U}, other{host, 0U};
	std::unique_ptr<CIcomRepeaterProtocolHandler> gateway;
	CIPEndpoint local, remote;
	unsigned char packet[2600]{};
	bool opened = false;

	int receive()
	{
		CIPEndpoint sender;
		for (int i = 0; i < 500; ++i) {
			int n = controller.read(packet, sizeof(packet), sender);
			if (n > 0) {
				if (local.getPort() == 0U)
					local = sender;
				EXPECT_EQ(local, sender) << "The gateway must keep its UDP endpoint.";
				return n;
			}
			std::this_thread::sleep_for(2ms);
		}
		return 0;
	}

	void SetUp() override
	{
		if (!controller.open()) {
			if (GetParam())
				GTEST_SKIP() << "IPv6 loopback is unavailable.";
			FAIL() << "The IPv4 controller should bind.";
		}
		ASSERT_TRUE(other.open()) << "A second port is needed to test sender filtering.";
		remote = CIPEndpoint(CIPAddress(host), controller.getPort());
		gateway = std::make_unique<CIcomRepeaterProtocolHandler>(host, 0U, host, controller.getPort());
		std::thread opening([this] { opened = gateway->open(); });
		const unsigned char init[] = {'I','N','I','T', 0,0,0x73,0,0,0};
		if (receive() == 10) {
			EXPECT_EQ(0, std::memcmp(packet, init, 10)) << "INIT must retain its wire format.";
			packet[6] = 0x72;
			EXPECT_TRUE(other.write(packet, 10, local)) << "Send a misleading INIT from another port.";
			std::this_thread::sleep_for(20ms);
			packet[4] = 0x12;
			packet[5] = 0x34;
			EXPECT_TRUE(controller.write(packet, 10, local)) << "The controller should answer INIT.";
		}
		opening.join();
		ASSERT_TRUE(opened) << "The gateway must accept the delayed controller response.";
	}

	void TearDown() override
	{
		if (opened)
			gateway->close();
	}

	REPEATER_TYPE next()
	{
		for (int i = 0; i < 500; ++i) {
			auto type = gateway->read();
			if (type != RT_NONE)
				return type;
			std::this_thread::sleep_for(2ms);
		}
		return RT_NONE;
	}

	void sendAndCheckAck(unsigned int size)
	{
		const unsigned char ack[] = {'D','S','T','R', packet[4],packet[5],0x72,0,0,0};
		ASSERT_TRUE(controller.write(packet, size, local)) << "Send the controller frame.";
		ASSERT_EQ(10, receive()) << "An ACK should be ten bytes long.";
		EXPECT_EQ(0, std::memcmp(packet, ack, 10)) << "Only the accepted frame should be acknowledged.";
	}
};

TEST_P(Icom, PollAndHeard)
{
	unsigned char heard[] = "DSTR\x00\x01\x73\x21\x00\x10" "F4FXL   F5ZEE  B";
	ASSERT_TRUE(other.write(heard, 26, local)) << "Send Heard from the wrong port.";
	ASSERT_TRUE(controller.write(heard, 25, local)) << "Send a truncated Heard frame.";
	const unsigned char poll[] = {'D','S','T','R',0,2,0x73,0,0,0};
	std::memcpy(packet, poll, 10);
	sendAndCheckAck(10);
	ASSERT_EQ(RT_POLL, next()) << "Only the poll should reach the queue.";
	std::unique_ptr<CPollData> data(gateway->readPoll());
	ASSERT_NE(nullptr, data) << "A poll should be available.";
	EXPECT_EQ(remote, data->getDestination()) << "The poll must identify the controller.";
	EXPECT_EQ(local.getPort(), data->getMyPort()) << "Keep the local UDP port.";
	EXPECT_EQ("icom_rp2c", data->getData1()) << "Retain the Icom poll marker.";

	std::memcpy(packet, heard, 26);
	sendAndCheckAck(26);
	ASSERT_EQ(RT_HEARD, next()) << "A full Heard frame should be accepted.";
	std::unique_ptr<CHeardData> user(gateway->readHeard());
	ASSERT_NE(nullptr, user) << "Heard data should be available.";
	EXPECT_EQ(remote, user->getDestination()) << "Heard must retain the controller endpoint.";
	EXPECT_EQ("F4FXL   ", user->getUser()) << "Preserve callsign padding.";
}

TEST_P(Icom, Voice)
{
	CAMBEData voice;
	voice.setId(42U);
	voice.setSeq(0U);
	sendAndCheckAck(voice.getIcomRepeaterData(packet, sizeof(packet)));
	ASSERT_EQ(RT_AMBE, next()) << "Voice should reach the gateway.";
	std::unique_ptr<CAMBEData> audio(gateway->readAMBE());
	ASSERT_NE(nullptr, audio) << "An AMBE frame should be available.";
	EXPECT_EQ(remote, audio->getDestination()) << "Voice must retain the controller endpoint.";

	CHeaderData header;
	header.setId(42U);
	header.setMyCall1("F4FXL   ");
	sendAndCheckAck(header.getIcomRepeaterData(packet, sizeof(packet), true));
	ASSERT_EQ(RT_HEADER, next()) << "A valid header should reach the gateway.";
	std::unique_ptr<CHeaderData> received(gateway->readHeader());
	ASSERT_NE(nullptr, received) << "A header should be available.";
	EXPECT_EQ(remote, received->getDestination()) << "Headers must retain the controller endpoint.";
	ASSERT_EQ(58, receive()) << "The single-module reply should start with a header.";
	EXPECT_EQ(0x1235, packet[4] * 256 + packet[5]) << "Only the configured controller can set the initial sequence.";
	ASSERT_EQ(58, receive()) << "Retry the header until the controller acknowledges it.";
	EXPECT_EQ(0x1235, packet[4] * 256 + packet[5]) << "A retry must keep the original sequence number.";
	const unsigned char ack[] = {'D','S','T','R',0x12,0x35,0x72,0,0,0};
	ASSERT_TRUE(controller.write(ack, 10, local)) << "Acknowledge the reply header.";
	ASSERT_EQ(29, receive()) << "The ACK should release the queued AMBE reply.";
	EXPECT_EQ(0x1236, packet[4] * 256 + packet[5]) << "Advance the sequence after the ACK.";
}

TEST_P(Icom, MaximumDD)
{
	unsigned char frame[CDDData::MAX_FRAME_LENGTH]{};
	frame[sizeof(frame) - 1] = 0x5a;
	CDDData dd;
	dd.setEthernetFrame(frame, sizeof(frame));
	ASSERT_TRUE(gateway->writeDD(dd)) << "Queue the maximum DD payload.";
	ASSERT_EQ(2560, receive()) << "Allow 60 bytes for the Icom header and lengths.";
	const unsigned char ack[] = {'D','S','T','R',packet[4],packet[5],0x72,0,0,0};
	ASSERT_TRUE(controller.write(ack, 10, local)) << "Acknowledge the outbound DD frame.";
	sendAndCheckAck(2560);
	ASSERT_EQ(RT_DD, next()) << "Accept a full-size DD frame.";
	std::unique_ptr<CDDData> data(gateway->readDD());
	ASSERT_NE(nullptr, data) << "DD data should be available.";
	EXPECT_EQ(remote, data->getDestination()) << "DD must retain the controller endpoint.";
	ASSERT_EQ(sizeof(frame), data->getEthernetFrame(packet, sizeof(packet))) << "Keep the entire payload.";
	EXPECT_EQ(0, std::memcmp(packet, frame, sizeof(frame))) << "DD should round-trip unchanged.";
}

INSTANTIATE_TEST_SUITE_P(Loopback, Icom, ::testing::Bool());
}
