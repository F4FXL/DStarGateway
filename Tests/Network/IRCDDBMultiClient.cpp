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

#include "IRCDDBMultiClient.h"
#include "RepeaterHandler.h"
#include "G2Destination.h"
#include <memory>
#include <gtest/gtest.h>

namespace {
class RepeaterReply : public CIRCDDBMultiClient {
public:
	explicit RepeaterReply(const std::string& address) : CIRCDDBMultiClient({}), m_address(address) {}

	bool findRepeater(const std::string& repeater) override
	{
		m_repeater = repeater;
		return true;
	}

	IRCDDB_RESPONSE_TYPE getMessageType() override
	{
		return m_repeater.empty() ? IDRT_NONE : IDRT_REPEATER;
	}

	bool receiveRepeater(std::string& repeater, std::string& gateway, CIPAddresses& addresses) override
	{
		repeater = m_repeater;
		m_repeater.clear();
		gateway = m_address.empty() ? "" : "F5ZOW  G";
		addresses = CIPAddresses(m_address);
		return true;
	}

private:
	std::string m_address;
	std::string m_repeater;
};

TEST(IRCDDBMultiClient, KeepRepeaterAddressInEitherOrder)
{
	for (const char* ip : {"192.0.2.1", "2001:db8::1", ""}) {
		for (bool first : {true, false}) {
			SCOPED_TRACE(ip);
			SCOPED_TRACE(first);
			CIRCDDBMultiClient client({new RepeaterReply(first ? ip : ""), new RepeaterReply(first ? "" : ip)});
			ASSERT_TRUE(client.findRepeater("F5ZOW  B"));
			ASSERT_EQ(IDRT_REPEATER, client.getMessageType()) << "A negative reply still counts towards completion.";
			std::string repeater, gateway;
			CIPAddresses addresses;
			ASSERT_TRUE(client.receiveRepeater(repeater, gateway, addresses));
			EXPECT_EQ("F5ZOW  B", repeater);
			EXPECT_EQ(*ip ? "F5ZOW  G" : "", gateway);
			EXPECT_EQ(ip, addresses.toString());
			EXPECT_EQ(IDRT_NONE, client.getMessageType()) << "One query produces a single reply.";
		}
	}
}

TEST(IRCDDBMultiClient, AggregateBothFamiliesInOneReply)
{
	for (bool first6 : {false, true}) {
		CIRCDDBMultiClient client({new RepeaterReply(first6 ? "2001:db8::1" : "192.0.2.1"),
		                           new RepeaterReply(first6 ? "192.0.2.1" : "2001:db8::1"), new RepeaterReply("")});
		ASSERT_TRUE(client.findRepeater("F5ZOW  B"));
		ASSERT_EQ(IDRT_REPEATER, client.getMessageType());
		std::string repeater, gateway;
		CIPAddresses addresses;
		ASSERT_TRUE(client.receiveRepeater(repeater, gateway, addresses));
		EXPECT_EQ(addresses.getAddress4(), CIPAddress("192.0.2.1"));
		EXPECT_EQ(addresses.getAddress6(), CIPAddress("2001:db8::1"));
		EXPECT_EQ(IDRT_NONE, client.getMessageType()) << "Only one header should be triggered.";
	}
}

TEST(IRCDDBMultiClient, RouteOneReplyThroughDifferentProtocols)
{
	CIRCDDBMultiClient client({new RepeaterReply("2001:db8::1"), new RepeaterReply("192.0.2.1")});
	ASSERT_TRUE(client.findRepeater("F5ZOW  B"));
	ASSERT_EQ(IDRT_REPEATER, client.getMessageType());
	std::string repeater, gateway;
	CIPAddresses addresses;
	ASSERT_TRUE(client.receiveRepeater(repeater, gateway, addresses));

	CCacheManager cache;
	cache.updateRepeater(repeater, gateway, addresses, DP_DEXTRA, false, false);
	std::unique_ptr<CRepeaterData> data(cache.findRepeater(repeater));
	ASSERT_NE(data, nullptr);
	const auto& entry = data->getGatewayData();
	CRepeaterHandler::setIPSelection(DP_G2, IPS_DUAL_PREFER_IPV6);
	CRepeaterHandler::setIPSelection(DP_DEXTRA, IPS_IPV4);
	const auto g2 = CRepeaterHandler::selectAddress(entry, DP_G2);
	EXPECT_EQ(CG2Destination::fromAddress(g2), CIPEndpoint(CIPAddress("2001:db8::1"), 9011U));
	EXPECT_EQ(CRepeaterHandler::selectAddress(entry, data->getProtocol()), CIPAddress("192.0.2.1"))
		<< "A failed DExtra IPv6 bind must not affect G2.";
	CRepeaterHandler::setIPSelection(DP_G2, IPS_IPV4);
	EXPECT_EQ(CG2Destination::fromAddress(CRepeaterHandler::selectAddress(entry, DP_G2)),
	          CIPEndpoint(CIPAddress("192.0.2.1"), 40000U));
}

TEST(IRCDDBMultiClient, DifferentGatewaysNeverShareAddresses)
{
	CIRCDDBMultiClientQuery q("", "F5ZOW  B", "F5ZOW  G", CIPAddresses("2001:db8::1"), "", "", IDRT_REPEATER);
	q.Update("", "F5ZOW  B", "F5ZEE  G", CIPAddresses("192.0.2.1"), "", "");
	EXPECT_EQ(q.getGateway(), "F5ZEE  G");
	EXPECT_FALSE(q.getAddresses().getAddress6().isValid());
	EXPECT_EQ(q.getAddresses().getAddress4(), CIPAddress("192.0.2.1"));
}

TEST(IRCDDBMultiClient, OlderReportCanOnlyCompleteTheSameRoute)
{
	CIRCDDBMultiClientQuery q("F4FXL   ", "F5ZOW  B", "F5ZOW  G", CIPAddresses("192.0.2.1"), "12:02:00", "", IDRT_USER);
	q.Update("F4FXL   ", "F5ZOW  B", "F5ZOW  G", CIPAddresses("2001:db8::1"), "12:01:00", "");
	q.Update("F4FXL   ", "F5ZOW  B", "F5ZOW  G", CIPAddresses("192.0.2.2"), "12:00:00", "");
	EXPECT_EQ(q.getTimestamp(), "12:02:00");
	EXPECT_EQ(q.getAddresses().getAddress4(), CIPAddress("192.0.2.1"));
	EXPECT_EQ(q.getAddresses().getAddress6(), CIPAddress("2001:db8::1"));
}

TEST(IRCDDBMultiClient, PreserveUserRouteAndAllowMoves)
{
	CIRCDDBMultiClientQuery q("F4FXL   ", "", "", {}, "", "", IDRT_USER);
	q.Update("F4FXL   ", "", "", CIPAddresses(""), "2026-12-24 13:00:00", "");
	q.Update("F4FXL   ", "F5ZOW  B", "F5ZOW  G", CIPAddresses("2001:db8::1"), "2026-12-24 12:00:00", "");
	q.Update("F4FXL   ", "", "", CIPAddresses(""), "", "");
	EXPECT_EQ("F5ZOW  B", q.getRepeater()) << "A missing address must not displace a usable route.";
	EXPECT_EQ("2001:db8::1", q.getAddresses().getAddress6().toString());
	q.Update("F4FXL   ", "F5ZEE  B", "F5ZEE  G", CIPAddresses("192.0.2.2"), "2026-12-24 12:01:00", "");
	q.Update("F4FXL   ", "F5ZOW  B", "F5ZOW  G", CIPAddresses("2001:db8::1"), "2026-12-24 12:00:00", "");
	EXPECT_EQ("F5ZEE  B", q.getRepeater()) << "An older route cannot undo a move.";
	EXPECT_EQ("F5ZEE  G", q.getGateway());
	EXPECT_EQ("192.0.2.2", q.getAddresses().getAddress4().toString());
	EXPECT_FALSE(q.getAddresses().getAddress6().isValid()) << "The old gateway must keep its IPv6 address.";
}
}

namespace {
class NatReply : public CIRCDDBMultiClient {
public:
	NatReply(IRCDDB_RESPONSE_TYPE type, bool success) :
		CIRCDDBMultiClient({}), m_type(type), m_success(success) {}

	IRCDDB_RESPONSE_TYPE getMessageType() override { return m_type; }

	bool receiveNATTraversalG2(std::string& address) override
	{
		m_type = IDRT_NONE;
		address = "2001:db8::1";
		return m_success;
	}

	bool receiveNATTraversalDextra(std::string& address, std::string& port) override
	{
		port = "30001";
		return receiveNATTraversalG2(address);
	}

	bool receiveNATTraversalDPlus(std::string& address, std::string& port) override
	{
		port = "20001";
		return receiveNATTraversalG2(address);
	}

private:
	IRCDDB_RESPONSE_TYPE m_type;
	bool m_success;
};

TEST(IRCDDBMultiClient, IgnoreFailedNatReads)
{
	for (auto type : {IDRT_NATTRAVERSAL_G2, IDRT_NATTRAVERSAL_DEXTRA, IDRT_NATTRAVERSAL_DPLUS}) {
		SCOPED_TRACE(type);
		CIRCDDBMultiClient client({new NatReply(type, false)});
		EXPECT_EQ(IDRT_NONE, client.getMessageType()) << "A failed read must not enqueue a NAT notification.";
	}
}

TEST(IRCDDBMultiClient, DeliverEachNatNotificationOnce)
{
	CIRCDDBMultiClient client({new NatReply(IDRT_NATTRAVERSAL_G2, true),
	                           new NatReply(IDRT_NATTRAVERSAL_DEXTRA, true),
	                           new NatReply(IDRT_NATTRAVERSAL_DPLUS, true)});
	std::string address, port;
	ASSERT_EQ(IDRT_NATTRAVERSAL_G2, client.getMessageType());
	ASSERT_TRUE(client.receiveNATTraversalG2(address));
	EXPECT_EQ("2001:db8::1", address);
	ASSERT_EQ(IDRT_NATTRAVERSAL_DEXTRA, client.getMessageType());
	ASSERT_TRUE(client.receiveNATTraversalDextra(address, port));
	EXPECT_EQ("30001", port);
	ASSERT_EQ(IDRT_NATTRAVERSAL_DPLUS, client.getMessageType());
	ASSERT_TRUE(client.receiveNATTraversalDPlus(address, port));
	EXPECT_EQ("20001", port);
	EXPECT_EQ(IDRT_NONE, client.getMessageType());
}
}
