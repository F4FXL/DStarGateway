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

#include "CCSData.h"
#include "ConnectData.h"
#include "HeardData.h"
#include "PollData.h"
#include "StatusData.h"
#include "TextData.h"
#include <gtest/gtest.h>
#include <array>

namespace {
const CIPEndpoint peer(CIPAddress("192.0.2.1"), 40000U);
constexpr unsigned int localPort = 30051U;

class ControlLengths : public ::testing::Test {
protected:
	std::array<unsigned char, 520U> buffer{};
	unsigned char* data = buffer.data();

	template<class Writer>
	void check(const char* format, unsigned int size, Writer write)
	{
		SCOPED_TRACE(format);
		buffer.fill(0xAAU);
		const auto original = buffer;
		EXPECT_EQ(0U, write(size - 1U)) << "Reject an undersized destination.";
		EXPECT_EQ(original, buffer) << "Do not write a partial packet.";
		ASSERT_EQ(size, write(size)) << "An exact fit must succeed.";
		EXPECT_EQ(0xAAU, buffer[size]) << "Leave the byte following the packet untouched.";
	}
};

TEST_F(ControlLengths, Connect)
{
	CConnectData decoded;
	for (auto type : {CT_LINK1, CT_LINK2, CT_UNLINK, CT_ACK, CT_NAK}) {
		SCOPED_TRACE(type);
		CConnectData packet("F5ZEE  B", "XRF208 C", type, peer);
		const bool reply = type == CT_ACK || type == CT_NAK;
		const unsigned int dextra = reply ? 14U : 11U;
		check("DExtra", dextra, [&](unsigned int n) { return packet.getDExtraData(data, n); });
		EXPECT_FALSE(decoded.setDExtraData(data, dextra - 1U, peer, localPort)) << "Reject a short DExtra packet.";
		EXPECT_TRUE(decoded.setDExtraData(data, dextra, peer, localPort)) << "Accept a complete DExtra packet.";

		const unsigned int dcs = reply ? 14U : type == CT_UNLINK ? 19U : 519U;
		check("DCS", dcs, [&](unsigned int n) { return packet.getDCSData(data, n); });
		EXPECT_FALSE(decoded.setDCSData(data, dcs - 1U, peer, localPort)) << "Reject a short DCS packet.";
		EXPECT_TRUE(decoded.setDCSData(data, dcs, peer, localPort)) << "Accept a complete DCS packet.";
		if (reply) {
			EXPECT_FALSE(decoded.setCCSData(data, 13U, peer, localPort)) << "CCS replies require 14 bytes.";
			EXPECT_TRUE(decoded.setCCSData(data, 14U, peer, localPort)) << "CCS accepts the DCS reply format.";
		} else {
			packet.setLocator("JN38AAextended");
			check("CCS", type == CT_UNLINK ? 19U : 39U, [&](unsigned int n) { return packet.getCCSData(data, n); });
		}

		const unsigned int dplus = reply ? 8U : type == CT_LINK2 ? 28U : 5U;
		check("DPlus", dplus, [&](unsigned int n) { return packet.getDPlusData(data, n); });
		EXPECT_FALSE(decoded.setDPlusData(data, dplus - 1U, peer, localPort)) << "Reject a short DPlus packet.";
		ASSERT_TRUE(decoded.setDPlusData(data, dplus, peer, localPort)) << "Accept a complete DPlus packet.";
		EXPECT_EQ(type, decoded.getType()) << "Preserve the DPlus command.";
	}
}

TEST_F(ControlLengths, Poll)
{
	CPollData decoded;
	for (auto direction : {DIR_INCOMING, DIR_OUTGOING}) {
		CPollData poll("F5ZEE  B", "DCS208 C", direction, peer);
		const unsigned int size = direction == DIR_OUTGOING ? 17U : 22U;
		check("DCS poll", size, [&](unsigned int n) { return poll.getDCSData(data, n); });
		EXPECT_FALSE(decoded.setDCSData(data, size - 1U, peer, localPort)) << "Reject incomplete DCS polls.";
		EXPECT_TRUE(decoded.setDCSData(data, size, peer, localPort)) << "Both DCS poll formats are valid.";
	}

	CPollData poll("F5ZEE  B", peer);
	check("DExtra poll", 9U, [&](unsigned int n) { return poll.getDExtraData(data, n); });
	EXPECT_FALSE(decoded.setDExtraData(data, 8U, peer, localPort)) << "The dongle flag is required.";
	check("CCS poll", 25U, [&](unsigned int n) { return poll.getCCSData(data, n); });
	EXPECT_FALSE(decoded.setCCSData(data, 24U, peer, localPort)) << "CCS polls require 25 bytes.";
	check("DPlus poll", 3U, [&](unsigned int n) { return poll.getDPlusData(data, n); });
	EXPECT_FALSE(decoded.setDPlusData(data, 2U, peer, localPort)) << "DPlus polls require three bytes.";
}

TEST_F(ControlLengths, RepeaterMessages)
{
	CTextData temporary("Temporary", peer, true);
	CTextData permanent("Permanent", peer, false);
	CStatusData status("Status", 1U);
	check("Temporary text", 25U, [&](unsigned int n) { return temporary.getHBRepeaterData(data, n); });
	check("Permanent text", 34U, [&](unsigned int n) { return permanent.getHBRepeaterData(data, n); });
	check("Status", 26U, [&](unsigned int n) { return status.getHBRepeaterData(data, n); });

	CHeardData heard;
	EXPECT_FALSE(heard.setIcomRepeaterData(data, 25U, peer)) << "Both Icom callsigns must fit.";
	EXPECT_TRUE(heard.setIcomRepeaterData(data, 26U, peer)) << "The second callsign ends at byte 26.";
	check("CCS heard", 100U, [&](unsigned int n) { return heard.getCCSData(data, n); });
	CCCSData end("F5ZEE  B", "F4FXL  B", CT_TERMINATE);
	check("CCS termination", 38U, [&](unsigned int n) { return end.getCCSData(data, n); });
	CCCSData info("F5ZEE  B", 0.0, 0.0, 0.0, 0.0, "", "", "", CT_INFO);
	check("CCS info", 133U, [&](unsigned int n) { return info.getCCSData(data, n); });
}

TEST_F(ControlLengths, InvalidInputs)
{
	CConnectData packet;
	CPollData poll;
	CCCSData ccs;
	EXPECT_FALSE(packet.setDCSData(nullptr, 519U, peer, localPort)) << "Reject a missing DCS buffer.";
	EXPECT_FALSE(poll.setDExtraData(data, 9U, CIPEndpoint(), localPort)) << "Reject a missing source port.";
	EXPECT_FALSE(ccs.setCCSData(nullptr, 20U, peer, localPort)) << "Reject a missing CCS buffer.";
	EXPECT_EQ(0U, poll.getDPlusData(nullptr, 3U)) << "Reject a missing poll destination.";
	CConnectData incomplete("F5ZEE", "XRF208 C", CT_LINK1, peer);
	EXPECT_EQ(0U, incomplete.getDExtraData(data, 11U)) << "The repeater module letter is required.";
	data[4] = 2U;
	EXPECT_FALSE(packet.setDPlusData(data, 5U, peer, localPort)) << "Only link and unlink use five bytes.";
}
}
