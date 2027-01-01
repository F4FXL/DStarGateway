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
#include "IRCDDBClient.h"
#include "Log.h"
#include "../Log/FakeLogTarget.h"
#include "RepeaterHandler.h"
#include "G2Destination.h"
#include <memory>
#include <gtest/gtest.h>

namespace {
class IRCDDBLogging : public ::testing::Test {
protected:
	CFakeLogTarget* target = nullptr;

	void SetUp() override
	{
		target = new CFakeLogTarget(LOG_INFO);
		CLog::addTarget(target);
	}

	void TearDown() override { CLog::finalise(); }

	unsigned int count(const std::string& text) const
	{
		unsigned int matches = 0U;
		for (const auto& line : target->m_messages)
			if (line.find(text) != std::string::npos)
				++matches;
		return matches;
	}
};

TEST_F(IRCDDBLogging, LogEachReplyBeforeAggregation)
{
	auto client = [](const std::string& host) {
		return new CIRCDDBClient(host, 9007U, "F4FXL", "secret", "");
	};
	CIRCDDBMultiClient networks({client("ircv4.example.org"), client("ircv6.example.org")});
	for (bool enabled : {false, true, false}) {
		SCOPED_TRACE(enabled);
		target->m_messages.clear();
		networks.setLogIRCDDBTraffic(enabled);
		ASSERT_TRUE(networks.findRepeater("F5ZOW  B"));
		ASSERT_EQ(IDRT_REPEATER, networks.getMessageType());
		std::string repeater, gateway;
		CIPAddresses addresses;
		ASSERT_TRUE(networks.receiveRepeater(repeater, gateway, addresses));
		EXPECT_EQ("F5ZOW  B", repeater);
		EXPECT_TRUE(addresses.empty());
		EXPECT_EQ(IDRT_NONE, networks.getMessageType()) << "Logging must preserve a single combined reply.";
		for (const std::string host : {"ircv4.example.org", "ircv6.example.org"}) {
			const auto prefix = "[" + host + "] ";
			EXPECT_EQ(enabled ? 1U : 0U, count(prefix + "Lookup REPEATER: F5ZOW  B"));
			EXPECT_EQ(enabled ? 1U : 0U, count(prefix + "REPEATER: F5ZOW  B NOT FOUND"));
		}
		EXPECT_EQ(0U, count("secret"));
	}
}

TEST_F(IRCDDBLogging, TrafficIsOptInForUserAndGatewayLookups)
{
	CIRCDDBMultiClient networks({new CIRCDDBClient("irc.example.org", 9007U, "F4FXL", "secret", "")});
	for (bool enabled : {false, true}) {
		if (enabled)
			networks.setLogIRCDDBTraffic(true);
		std::string user, repeater, gateway;
		CIPAddresses addresses;
		ASSERT_TRUE(networks.findUser("F4FXL   "));
		ASSERT_EQ(IDRT_USER, networks.getMessageType());
		ASSERT_TRUE(networks.receiveUser(user, repeater, gateway, addresses));
		EXPECT_EQ(user, "F4FXL   ");
		ASSERT_TRUE(networks.findGateway("F5ZOW  G"));
		ASSERT_EQ(IDRT_GATEWAY, networks.getMessageType());
		ASSERT_TRUE(networks.receiveGateway(gateway, addresses));
		EXPECT_EQ(gateway, "F5ZOW  G");
		EXPECT_EQ(enabled ? 1U : 0U, count("[irc.example.org] USER: F4FXL    NOT FOUND"));
		EXPECT_EQ(enabled ? 1U : 0U, count("[irc.example.org] GATEWAY: F5ZOW  G NOT FOUND"));
	}
}

// Convert before dividing so a timeout expressed in whole seconds keeps its fractions.
constexpr std::chrono::steady_clock::duration queryTimeout = IRCDDB_QUERY_TIMEOUT;
constexpr auto tick = std::chrono::steady_clock::duration{1};

class NetworkState : public CIRCDDBMultiClient {
public:
	NetworkState() : CIRCDDBMultiClient({}) {}
	int state = 0;
	int getConnectionState() override { return state; }
};

TEST(IRCDDBMultiClient, CountOnlySynchronizedNetworks)
{
	auto* first = new NetworkState;
	auto* second = new NetworkState;
	CIRCDDBMultiClient networks({first, second});
	auto check = [&](int state, unsigned int connected) {
		const auto status = networks.getConnectionStatus();
		EXPECT_EQ(state, status.state) << "The count must agree with the overall state.";
		EXPECT_EQ(connected, status.connected) << "Only fully synchronized networks should count.";
		EXPECT_EQ(2U, status.total) << "Offline networks should remain in the total.";
	};

	check(0, 0U);
	first->state = 7;
	second->state = 6;
	check(7, 1U);
	second->state = 7;
	check(7, 2U);
	first->state = 10;
	check(7, 1U);
	second->state = 0;
	check(10, 0U);
}

TEST(IRCDDBMultiClient, OverallStateFollowsAvailableNetworks)
{
	auto* first = new NetworkState;
	auto* second = new NetworkState;
	CIRCDDBMultiClient networks({first, second});
	EXPECT_EQ(0, networks.getConnectionState()) << "Both networks start disconnected.";

	for (int unavailable : {0, 3, 10}) {
		SCOPED_TRACE(unavailable);
		first->state = unavailable;
		second->state = 7;
		EXPECT_EQ(7, networks.getConnectionState()) << "The second network alone is operational.";
		first->state = 7;
		second->state = unavailable;
		EXPECT_EQ(7, networks.getConnectionState()) << "The first network alone is operational.";
	}

	first->state = 0;
	second->state = 4;
	EXPECT_EQ(4, networks.getConnectionState()) << "Report synchronization when no network is ready.";
	first->state = 6;
	second->state = 10;
	EXPECT_EQ(6, networks.getConnectionState()) << "An error on one network must not mask another connecting.";
	first->state = 0;
	EXPECT_EQ(10, networks.getConnectionState()) << "Keep the error state when no connection remains.";
	second->state = 7;
	EXPECT_EQ(7, networks.getConnectionState()) << "Recovery must be visible without restarting the gateway.";
}

class TimedMultiClient : public CIRCDDBMultiClient {
public:
	using CIRCDDBMultiClient::CIRCDDBMultiClient;
	void setElapsed(Clock::duration elapsed) { m_now = Clock::time_point(elapsed); }

private:
	Clock::time_point m_now{};
	Clock::time_point now() const override { return m_now; }
};

class UserReply : public CIRCDDBMultiClient {
public:
	UserReply() : CIRCDDBMultiClient({}) {}

	void report(const std::string& repeater, const std::string& address, const std::string& timestamp)
	{
		m_repeater = repeater;
		m_address = address;
		m_timestamp = timestamp;
		m_ready = true;
	}

	bool findUser(const std::string&) override { return true; }
	IRCDDB_RESPONSE_TYPE getMessageType() override { return m_ready ? IDRT_USER : IDRT_NONE; }

	bool receiveUser(std::string& user, std::string& repeater, std::string& gateway,
	                 CIPAddresses& addresses, std::string& timestamp) override
	{
		m_ready = false;
		user = "F4ABC   ";
		repeater = m_repeater;
		gateway = repeater.empty() ? "" : repeater.substr(0, 7) + "G";
		addresses = CIPAddresses(m_address);
		timestamp = m_timestamp;
		return true;
	}

private:
	bool m_ready = false;
	std::string m_repeater, m_address, m_timestamp;
};

TEST(IRCDDBMultiClient, OfflineNetworkDoesNotDelayUserReply)
{
	auto* active = new UserReply;
	auto* offline = new CIRCDDBClient("::1", 9007U, "F4FXL", "", "", "127.0.0.1", "::1", true, true);
	TimedMultiClient networks({offline, active});
	ASSERT_TRUE(networks.findUser("F4ABC   ")) << "A disconnected client should supply an empty reply.";
	active->report("F5ZOW  B", "192.0.2.1", "2026-12-26 14:00:00");
	ASSERT_EQ(IDRT_USER, networks.getMessageType()) << "The IPv4 answer should be ready without advancing the timeout.";
	std::string user, repeater, gateway, timestamp;
	CIPAddresses addresses;
	ASSERT_TRUE(networks.receiveUser(user, repeater, gateway, addresses, timestamp)) << "The combined reply should be readable.";
	EXPECT_EQ("192.0.2.1", addresses.toString()) << "The offline network must not erase the working route.";
}

TEST(IRCDDBMultiClient, CountDistinctNetworksAndKeepNewestLocation)
{
	auto* first = new UserReply;
	auto* second = new UserReply;
	auto* third = new UserReply;
	TimedMultiClient client({first, second, third});
	ASSERT_TRUE(client.findUser("F4ABC   "));
	first->report("F5ZOW  B", "2001:db8::1", "2026-12-26 14:00:00");
	second->report("F5ZOW  B", "192.0.2.1", "2026-12-26 14:00:00");
	EXPECT_EQ(IDRT_NONE, client.getMessageType());
	second->report("F4ABC  B", "192.0.2.2", "2026-12-26 15:00:00");
	EXPECT_EQ(IDRT_NONE, client.getMessageType()) << "A second report from the same client cannot complete the lookup.";
	third->report("", "", "");
	ASSERT_EQ(IDRT_USER, client.getMessageType()) << "A negative answer counts and completes the lookup immediately.";
	std::string user, repeater, gateway, timestamp;
	CIPAddresses addresses;
	ASSERT_TRUE(client.receiveUser(user, repeater, gateway, addresses, timestamp));
	EXPECT_EQ("F4ABC  G", gateway);
	EXPECT_EQ("2026-12-26 15:00:00", timestamp);
	EXPECT_EQ("192.0.2.2", addresses.toString()) << "The previous repeater's IPv6 must not follow the user.";
	EXPECT_EQ(IDRT_NONE, client.getMessageType());
}

TEST(IRCDDBMultiClient, PublishPartialResultOnceAfterTimeout)
{
	auto* active = new UserReply;
	auto* silent = new UserReply;
	TimedMultiClient client({active, silent});
	ASSERT_TRUE(client.findUser("F4ABC   "));
	client.setElapsed(queryTimeout / 2);
	active->report("F5ZOW  B", "192.0.2.1", "2026-12-26 14:00:00");
	EXPECT_EQ(IDRT_NONE, client.getMessageType());
	client.setElapsed(queryTimeout - tick);
	EXPECT_EQ(IDRT_NONE, client.getMessageType());
	client.setElapsed(queryTimeout);
	ASSERT_EQ(IDRT_USER, client.getMessageType()) << "Measure the timeout from the request, not the first reply.";
	std::string user, repeater, gateway;
	CIPAddresses addresses;
	ASSERT_TRUE(client.receiveUser(user, repeater, gateway, addresses));
	EXPECT_EQ("192.0.2.1", addresses.toString());
	EXPECT_EQ(IDRT_NONE, client.getMessageType());
	silent->report("F5ZOW  B", "2001:db8::1", "2026-12-26 14:00:00");
	ASSERT_EQ(IDRT_USER, client.getMessageType()) << "A late report remains an independent directory update.";
	ASSERT_TRUE(client.receiveUser(user, repeater, gateway, addresses));
	EXPECT_EQ("2001:db8::1", addresses.toString());
}

TEST(IRCDDBMultiClient, RestartLookupWithNoSavedReplies)
{
	auto* first = new UserReply;
	auto* second = new UserReply;
	TimedMultiClient client({first, second});
	ASSERT_TRUE(client.findUser("F4ABC   "));
	first->report("F5ZOW  B", "2001:db8::1", "2026-12-26 14:00:00");
	EXPECT_EQ(IDRT_NONE, client.getMessageType());
	constexpr auto restart = queryTimeout / 2;
	client.setElapsed(restart);
	ASSERT_TRUE(client.findUser("F4ABC   "));
	second->report("", "", "");
	client.setElapsed(queryTimeout);
	EXPECT_EQ(IDRT_NONE, client.getMessageType()) << "Neither the first response nor its deadline may carry over.";
	client.setElapsed(restart + queryTimeout);
	ASSERT_EQ(IDRT_USER, client.getMessageType());
	std::string user, repeater, gateway;
	CIPAddresses addresses;
	ASSERT_TRUE(client.receiveUser(user, repeater, gateway, addresses));
	EXPECT_EQ("F4ABC   ", user);
	EXPECT_TRUE(addresses.empty()) << "A previous lookup must not supply a stale address.";
	EXPECT_EQ(IDRT_NONE, client.getMessageType());
}

TEST(IRCDDBMultiClient, SilentLookupsKeepTheirTypeAndCallsign)
{
	TimedMultiClient client({new UserReply});
	constexpr auto offset = queryTimeout / 4;
	ASSERT_TRUE(client.findUser("F4ABC   "));
	client.setElapsed(offset);
	ASSERT_TRUE(client.findRepeater("F4ABC   "));
	client.setElapsed(2 * offset);
	ASSERT_TRUE(client.findGateway("F4ABC  G"));
	std::string user, repeater, gateway;
	CIPAddresses addresses;
	client.setElapsed(queryTimeout);
	ASSERT_EQ(IDRT_USER, client.getMessageType());
	ASSERT_TRUE(client.receiveUser(user, repeater, gateway, addresses));
	EXPECT_EQ("F4ABC   ", user);
	EXPECT_TRUE(addresses.empty());
	EXPECT_EQ(IDRT_NONE, client.getMessageType());
	client.setElapsed(queryTimeout + offset);
	ASSERT_EQ(IDRT_REPEATER, client.getMessageType());
	ASSERT_TRUE(client.receiveRepeater(repeater, gateway, addresses));
	EXPECT_EQ("F4ABC   ", repeater);
	EXPECT_TRUE(addresses.empty());
	client.setElapsed(queryTimeout + 2 * offset);
	ASSERT_EQ(IDRT_GATEWAY, client.getMessageType());
	ASSERT_TRUE(client.receiveGateway(gateway, addresses));
	EXPECT_EQ("F4ABC  G", gateway);
	EXPECT_TRUE(addresses.empty());
	client.setElapsed(2 * queryTimeout);
	EXPECT_EQ(IDRT_NONE, client.getMessageType()) << "Expired queries should be removed.";
}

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
