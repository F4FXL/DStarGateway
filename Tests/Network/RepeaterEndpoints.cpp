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

#include "DummyRepeaterProtocolHandler.h"
#include "RepeaterHandler.h"
#include "NetUtils.h"
#include <gtest/gtest.h>
#include <array>

namespace {
const CIPEndpoint v4(CIPAddress("192.0.2.35"), 20011U);
const CIPEndpoint v6(CIPAddress("fe80::35%2"), 20011U);
const CIPEndpoint otherPort(v6.getAddress(), 20012U);
const CIPEndpoint otherScope(CIPAddress("fe80::35%3"), 20011U);

class Controller : public CDummyRepeaterProtocolHandler {
public:
	CIPEndpoint headerDestination, statusDestination;

	bool writeHeader(CHeaderData& header) override
	{
		headerDestination = header.getDestination();
		return true;
	}

	bool writeStatus(CStatusData& status) override
	{
		statusDestination = status.getDestination();
		return true;
	}
};

class RepeaterEndpoints : public ::testing::Test {
protected:
	Controller a, b, c;

	void add(const std::string& band, const CIPEndpoint& peer, Controller& controller)
	{
		CRepeaterHandler::add("F5ZEE", band, peer.getAddress().toString(), peer.getPort(), HW_HOMEBREW,
			"", false, RECONNECT_NEVER, false, 0.0, 0.0, 0.0, 0.0, 0.0, 0.0,
			"", "", "", &controller, 0U, 0U, 0U);
	}

	void SetUp() override
	{
		CRepeaterHandler::initialise(3U);
		add("A", v4, a);
		add("B", v6, b);
		add("C", otherPort, c);
	}

	void TearDown() override
	{
		CRepeaterHandler::finalise();
	}
};

TEST_F(RepeaterEndpoints, HeaderUsesAddressAndModule)
{
	CHeaderData header;
	header.setRptCall1("F5ZEE  B");
	header.setDestination(otherPort);
	auto* repeater = CRepeaterHandler::findDVRepeater(header);
	ASSERT_NE(repeater, nullptr) << "The source port should not override the RPT1 module.";
	EXPECT_EQ(repeater, CRepeaterHandler::findDVRepeater("F5ZEE  B")) << "RPT1 should select module B.";
	header.setDestination(otherScope);
	EXPECT_EQ(CRepeaterHandler::findDVRepeater(header), nullptr) << "The IPv6 scope must match.";
	header.setDestination(v4);
	EXPECT_EQ(CRepeaterHandler::findDVRepeater(header), nullptr) << "The IPv4 sender cannot claim module B.";
	header.setRptCall1("F5ZEE  A");
	EXPECT_EQ(CRepeaterHandler::findDVRepeater(header), CRepeaterHandler::findDVRepeater("F5ZEE  A"))
		<< "Legacy IPv4 headers should still select their own module.";
}

TEST_F(RepeaterEndpoints, PollUsesAddressAndPort)
{
	EXPECT_EQ(CRepeaterHandler::findRepeater(CPollData(v6)), CRepeaterHandler::findDVRepeater("F5ZEE  B"))
		<< "The first IPv6 port should identify B.";
	EXPECT_EQ(CRepeaterHandler::findRepeater(CPollData(otherPort)), CRepeaterHandler::findDVRepeater("F5ZEE  C"))
		<< "The second port on the same host should identify C.";
	EXPECT_EQ(CRepeaterHandler::findRepeater(CPollData(otherScope)), nullptr) << "A different scope must not match.";
	EXPECT_EQ(CRepeaterHandler::findRepeater(CPollData(CIPEndpoint(v6.getAddress(), 20013U))), nullptr)
		<< "An unknown UDP port must not match a poll.";
}

TEST_F(RepeaterEndpoints, SendsToConfiguredPeer)
{
	auto* repeater = CRepeaterHandler::findDVRepeater("F5ZEE  B");
	ASSERT_NE(repeater, nullptr) << "Module B must be registered.";
	CHeaderData header;
	header.setDestination(v4);
	ASSERT_TRUE(repeater->process(header, DIR_INCOMING, AS_DUP)) << "Homebrew should accept a duplicate header.";
	EXPECT_EQ(b.headerDestination, v6) << "The outgoing header should use the configured repeater destination.";
	CStatusData status("Ready", 1U);
	CRepeaterHandler::writeStatus(status);
	EXPECT_EQ(a.statusDestination, v4) << "The IPv4 controller should receive its own address.";
	EXPECT_EQ(b.statusDestination, v6) << "The IPv6 controller should retain its scope.";
	EXPECT_EQ(c.statusDestination, otherPort) << "Module C should retain its distinct port.";
}

TEST(RepeaterFrames, TextAndStatusWireFormat)
{
	const auto legacy = CNetUtils::toIPv4(v4.getAddress());
	CTextData text(LS_LINKED_DCS, "XLX208 C", "Linked", v6);
	CTextData old(LS_LINKED_DCS, "XLX208 C", "Linked", legacy, v4.getPort());
	std::array<unsigned char, 34> bytes{}, expected{};
	ASSERT_EQ(text.getHBRepeaterData(bytes.data(), bytes.size()), 34U) << "Permanent text is 34 bytes.";
	ASSERT_EQ(old.getHBRepeaterData(expected.data(), expected.size()), 34U) << "The legacy constructor should still work.";
	EXPECT_EQ(bytes, expected) << "Changing the transport must not alter text bytes.";
	EXPECT_EQ(text.getDestination(), v6) << "Permanent text should carry the IPv6 endpoint.";
	EXPECT_EQ(old.getDestination(), v4) << "The IPv4 adapter should preserve the port.";
	EXPECT_EQ(text.getAddress().s_addr, INADDR_NONE) << "IPv6 must not be truncated into an IPv4 address.";
	CTextData temporary("Ready", v6);
	EXPECT_EQ(temporary.getHBRepeaterData(bytes.data(), bytes.size()), 25U) << "Temporary text is 25 bytes.";
	EXPECT_EQ(bytes[4], 1U) << "The temporary text flag should be set.";
	CStatusData status("Ready", 2U);
	status.setDestination(legacy, v4.getPort());
	EXPECT_EQ(status.getDestination(), v4) << "Legacy status destinations should use host-order ports.";
	status.setDestination(v6);
	ASSERT_EQ(status.getHBRepeaterData(bytes.data(), bytes.size()), 26U) << "Status is 26 bytes.";
	EXPECT_EQ(bytes[5], 2U) << "The status index should stay in byte five.";
	EXPECT_EQ(std::string(bytes.begin() + 6, bytes.begin() + 26), "Ready               ")
		<< "Status text must remain padded to twenty bytes.";
}

TEST(RepeaterFrames, DigitalDataRoundTrip)
{
	CDDData frame;
	frame.setRptCall1("F5ZEE  A");
	const unsigned char payload[] = "0123456789ABCDEF";
	frame.setEthernetFrame(payload, 16U);
	unsigned char bytes[2000] = {};
	for (const auto& peer : {v4, v6}) {
		SCOPED_TRACE(peer.toString());
		for (bool icom : {false, true}) {
			SCOPED_TRACE(icom ? "Icom" : "Homebrew");
			const auto size = icom ? frame.getIcomRepeaterData(bytes, sizeof(bytes)) : frame.getHBRepeaterData(bytes, sizeof(bytes));
			ASSERT_EQ(size, icom ? 76U : 60U) << "The DD envelope must not include IP metadata.";
			CDDData decoded;
			ASSERT_TRUE(icom ? decoded.setIcomRepeaterData(bytes, size, peer) : decoded.setHBRepeaterData(bytes, size, peer))
				<< "A complete DD packet should decode.";
			CDDData copy(decoded);
			EXPECT_EQ(copy.getDestination(), peer) << "The sender should survive decoding and copying.";
			EXPECT_EQ(copy.getRptCall1(), "F5ZEE  A") << "RPT1 must be read after the protocol prefix.";
			unsigned char result[16];
			ASSERT_EQ(copy.getEthernetFrame(result, sizeof(result)), 16U) << "The payload length should be preserved.";
			EXPECT_EQ(std::string(result, result + 16), "0123456789ABCDEF") << "Ethernet bytes should round-trip.";
		}
	}
}

TEST(NetUtils, IPv4EndpointConversion)
{
	const in_addr address{htonl(0xC0000223U)};
	EXPECT_EQ(CNetUtils::fromIPv4(address, v4.getPort()), v4) << "Decode an IPv4 address in network byte order.";
	EXPECT_EQ(CNetUtils::toIPv4(v4.getAddress()).s_addr, address.s_addr) << "Preserve IPv4 network byte order.";
	EXPECT_EQ(CNetUtils::toIPv4(v6.getAddress()).s_addr, INADDR_NONE) << "Never truncate an IPv6 address.";
	EXPECT_FALSE(CNetUtils::fromIPv4(address, 65536U).getAddress().isValid()) << "Reject an overflowing port.";
}

TEST(RepeaterFrames, DigitalDataAndLengths)
{
	CDDData frame;
	unsigned char bytes[60] = {};
	ASSERT_TRUE(frame.setHBRepeaterData(bytes, sizeof(bytes), v4)) << "Homebrew should accept the IPv4 sender.";
	EXPECT_EQ(frame.getDestination(), v4) << "Homebrew should expose the full source endpoint.";
	frame.setDestination(otherPort);
	EXPECT_EQ(frame.getDestination(), otherPort) << "Changing the DD destination should retain the IPv6 scope.";
	EXPECT_EQ(frame.getYourPort(), otherPort.getPort()) << "The DD port should follow the new destination.";
	EXPECT_FALSE(frame.setHBRepeaterData(bytes, 43U, v6)) << "An incomplete Homebrew header must be rejected.";
	EXPECT_FALSE(frame.setIcomRepeaterData(bytes, 59U, v6)) << "Both Icom length bytes are required.";
	bytes[58] = 16U;
	EXPECT_FALSE(frame.setIcomRepeaterData(bytes, sizeof(bytes), v6)) << "The declared payload must fit in the packet.";
	EXPECT_EQ(frame.getHBRepeaterData(bytes, 59U), 0U) << "A short Homebrew buffer must not receive a partial DD packet.";
	EXPECT_EQ(frame.getIcomRepeaterData(bytes, sizeof(bytes)), 0U) << "A short output buffer must not receive a partial DD packet.";
}
}
