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

#include "DPlusAuthenticator.h"
#include <netinet/in.h>
#include <sys/socket.h>
#include "UDPReaderWriter.h"
#include <gtest/gtest.h>
#include <array>
#include <cstring>
#include <future>
#include <memory>
#include <poll.h>
#include <unistd.h>

namespace {
class TestAuthenticator : public CDPlusAuthenticator {
public:
	using CDPlusAuthenticator::CDPlusAuthenticator;
	using CDPlusAuthenticator::authenticate;
	using CDPlusAuthenticator::poll;
};

using Bytes = std::vector<unsigned char>;

Bytes entry(const std::string& name, const std::string& address, bool active = true)
{
	Bytes data(26U, 0U);
	address.copy(reinterpret_cast<char*>(data.data()), 16U);
	name.copy(reinterpret_cast<char*>(data.data() + 16U), 8U);
	data[25] = active ? 0x80U : 0U;
	return data;
}

Bytes packet(std::initializer_list<Bytes> entries)
{
	Bytes data{0U, 0xC0U, 1U, 0U, 0U, 0U, 0U, 0U};
	for (const auto& record : entries)
		data.insert(data.end(), record.begin(), record.end());
	data[0] = data.size() & 0xFFU;
	data[1] |= data.size() >> 8U;
	return data;
}

class DPlusAuth : public ::testing::Test {
protected:
	CCacheManager cache;
	int listener = -1;
	unsigned short port = 0U;

	~DPlusAuth() override
	{
		if (listener >= 0)
			::close(listener);
	}

	bool listenOn(int family)
	{
		sockaddr_in v4{};
		sockaddr_in6 v6{};
		v4.sin_family = AF_INET;
		v4.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
		v6.sin6_family = AF_INET6;
		v6.sin6_addr = in6addr_loopback;

		const bool ipv6 = family == AF_INET6;
		auto* raw = ipv6 ? reinterpret_cast<sockaddr*>(&v6) : reinterpret_cast<sockaddr*>(&v4);
		socklen_t size = ipv6 ? sizeof(v6) : sizeof(v4);
		listener = ::socket(family, SOCK_STREAM, 0);
		if (listener < 0 || ::bind(listener, raw, size) || ::getsockname(listener, raw, &size))
			return false;
		port = ntohs(ipv6 ? v6.sin6_port : v4.sin_port);
		return ::listen(listener, 1) == 0;
	}

	bool exchange(TestAuthenticator& client, const std::string& host, const Bytes& reply)
	{
		auto result = std::async(std::launch::async, [&] { return client.authenticate(host, port); });
		pollfd fd{listener, POLLIN, 0};
		if (::poll(&fd, 1, 3000) <= 0) {
			ADD_FAILURE() << "The authenticator should contact the test server.";
			return false;
		}
		const int peer = ::accept(listener, nullptr, nullptr);
		if (peer < 0) {
			ADD_FAILURE() << "The mock directory should accept the TCP connection.";
			return false;
		}
		const timeval timeout{3, 0};
		::setsockopt(peer, SOL_SOCKET, SO_RCVTIMEO, &timeout, sizeof(timeout));
		std::array<unsigned char, 56> request{};
		EXPECT_EQ(::recv(peer, request.data(), request.size(), MSG_WAITALL), 56)
			<< "DPlus authentication should send exactly 56 request bytes.";
		EXPECT_EQ(request[0], 0x38U) << "The request length byte should be 56.";
		EXPECT_EQ(request[1], 0xC0U) << "The TCP request should carry the DPlus authentication flags.";
		EXPECT_EQ(request[2], 1U) << "The DPlus command byte should be one.";
		EXPECT_EQ(request[3], 0U) << "TCP authentication should use subcommand zero.";
		EXPECT_EQ(std::string(request.begin() + 4, request.end()),
		          "F5ZEE   DV019999        W7IB2       DHS0257         ")
			<< "The login, client identifiers and padding should match the legacy packet.";
		if (!reply.empty()) {
			EXPECT_EQ(::send(peer, reply.data(), 1U, MSG_NOSIGNAL), 1) << "The first length byte should be sent separately.";
			if (reply.size() > 1U) {
				EXPECT_EQ(::send(peer, reply.data() + 1U, reply.size() - 1U, MSG_NOSIGNAL), static_cast<ssize_t>(reply.size() - 1U))
					<< "The server should send the remaining directory bytes.";
			}
		}
		::close(peer);
		return result.get();
	}

	void checkPoll(TestAuthenticator& client, CUDPReaderWriter& receiver, const std::string& host)
	{
		ASSERT_TRUE(client.poll(host, receiver.getPort(), '2')) << "The DPlus poll should reach " << host;
		unsigned char data[64] = {};
		CIPEndpoint sender;
		ASSERT_EQ(receiver.read(data, sizeof(data), sender), 56) << "A DPlus poll should contain 56 bytes.";
		EXPECT_EQ(sender.getAddress(), CIPAddress(host)) << "The poll should use the matching loopback bind.";
		EXPECT_EQ(data[1], 0x20U) << "The UDP poll should use the poll flags.";
		EXPECT_EQ(data[3], 1U) << "The poll should use subcommand one.";
		EXPECT_EQ(std::string(data + 4, data + 56), "F5ZEE   DV019999F5ZEE   W7IB2       DHS0257         ")
			<< "The poll should repeat the padded callsign in both fields.";
	}
};

TEST_F(DPlusAuth, IPv4DirectoryAndLegacyPoll)
{
	ASSERT_TRUE(listenOn(AF_INET)) << "The directory should listen on IPv4 loopback.";
	TestAuthenticator client("", "F5ZEE  G", "127.0.0.1", "", false, &cache);
	auto reply = packet({entry("REF001", "192.0.2.1"), entry("REF002", "192.0.2.2", false),
	                     entry("XRF001", "192.0.2.3"), entry("REF003", "invalid"), entry("REF004", "2001:db8::4")});
	ASSERT_TRUE(exchange(client, "127.0.0.1", reply)) << "A complete IPv4 directory should be accepted.";
	std::unique_ptr<CRepeaterData> route(cache.findRepeater("REF001 C"));
	ASSERT_NE(route, nullptr) << "Module C should resolve using the normalized gateway callsign.";
	EXPECT_EQ(route->getGateway(), "REF001 G") << "The callsign should keep its prefix and end in G.";
	EXPECT_EQ(route->getGatewayData().getAddress4(), CIPAddress("192.0.2.1")) << "The fixed-width IPv4 field should stop at the first NUL.";
	EXPECT_EQ(route->getProtocol(), DP_DPLUS) << "The imported entry should select DPlus.";
	EXPECT_EQ(cache.findGateway("REF002 G"), nullptr) << "Inactive entries should be ignored.";
	EXPECT_EQ(cache.findGateway("XRF001 G"), nullptr) << "XRF entries should stay outside the DPlus directory.";
	EXPECT_EQ(cache.findGateway("REF003 G"), nullptr) << "An invalid address should be skipped.";
	std::unique_ptr<CGatewayData> v6(cache.findGateway("REF004 G"));
	ASSERT_NE(v6, nullptr);
	EXPECT_EQ(v6->getAddress6(), CIPAddress("2001:db8::4")) << "An IPv4 transport can publish IPv6 routes.";

	CUDPReaderWriter receiver("127.0.0.1", 0U);
	ASSERT_TRUE(receiver.open()) << "The IPv4 poll receiver should bind.";
	checkPoll(client, receiver, "127.0.0.1");
	EXPECT_FALSE(client.poll("::1", receiver.getPort(), '2')) << "An IPv4-only poll should reject IPv6.";
}

TEST_F(DPlusAuth, IPv6TransportAndMixedDirectory)
{
	if (!listenOn(AF_INET6))
		GTEST_SKIP() << "IPv6 loopback unavailable.";
	TestAuthenticator client("F5ZEE", "F4FXL  G", "", "::1", true, &cache);
	auto reply = packet({entry("REF001  ", "192.0.2.1       "), entry("REF002", "192.0.2.2")});
	const auto next = packet({entry("REF001", "2001:db8::1")});
	reply.insert(reply.end(), next.begin(), next.end());
	ASSERT_TRUE(exchange(client, "::1", reply)) << "The IPv6 server should deliver both directory packets.";
	std::unique_ptr<CGatewayData> gateway(cache.findGateway("REF001 G"));
	ASSERT_NE(gateway, nullptr) << "The same gateway should be found across two directory packets.";
	EXPECT_EQ(gateway->getAddress6(), CIPAddress("2001:db8::1")) << "The short IPv6 literal should remain available.";
	gateway.reset(cache.findGateway("REF001 G"));
	ASSERT_NE(gateway, nullptr) << "The IPv4 candidate should remain cached.";
	EXPECT_EQ(gateway->getAddress4(), CIPAddress("192.0.2.1")) << "The directory should retain the space-padded record.";
	gateway.reset(cache.findGateway("REF002 G"));
	ASSERT_NE(gateway, nullptr) << "An IPv6 transport should also carry IPv4-only directory entries.";
	EXPECT_EQ(gateway->getAddress4(), CIPAddress("192.0.2.2")) << "Directory addresses should be independent of the server family.";
	CUDPReaderWriter receiver("::1", 0U);
	ASSERT_TRUE(receiver.open()) << "The IPv6 poll receiver should bind.";
	checkPoll(client, receiver, "::1");
}

TEST_F(DPlusAuth, DirectoryUpdatesOnlyThePublishedFamily)
{
	ASSERT_TRUE(listenOn(AF_INET));
	TestAuthenticator client("F5ZEE", "F5ZEE  G", "127.0.0.1", "", false, &cache);
	const CIPAddress old4("192.0.2.10"), old6("2001:db8:1234:5678::1");
	ASSERT_TRUE(cache.updateHost("REF001 G", {old4, old6}, DP_DPLUS, false));
	ASSERT_TRUE(cache.updateHost("REF002 G", {old4, old6}, DP_DPLUS, false));
	cache.updateGateway("F5ZOW  G", CIPAddresses(old6.toString()), DP_DEXTRA, false, false);

	const auto reply = packet({entry("REF001", "192.0.2.1"), entry("REF002", "2001:db8::2"),
	                           entry("F5ZOW", "192.0.2.3")});
	ASSERT_TRUE(exchange(client, "127.0.0.1", reply));
	std::unique_ptr<CGatewayData> gateway(cache.findGateway("REF001 G"));
	ASSERT_NE(gateway, nullptr);
	EXPECT_EQ(gateway->getAddress4(), CIPAddress("192.0.2.1"));
	EXPECT_EQ(gateway->getAddress6(), old6) << "An IPv4 refresh must preserve the Hosts IPv6 address.";
	gateway.reset(cache.findGateway("REF002 G"));
	ASSERT_NE(gateway, nullptr);
	EXPECT_EQ(gateway->getAddress4(), old4) << "An IPv6 refresh must preserve the Hosts IPv4 address.";
	EXPECT_EQ(gateway->getAddress6(), CIPAddress("2001:db8::2"));
	gateway.reset(cache.findGateway("F5ZOW  G"));
	ASSERT_NE(gateway, nullptr);
	EXPECT_EQ(gateway->getProtocol(), DP_DPLUS);
	EXPECT_EQ(gateway->getAddress4(), CIPAddress("192.0.2.3"));
	EXPECT_EQ(gateway->getAddress6(), old6) << "Confirming DPlus must preserve an IPv6 learned via ircDDB.";
}

TEST_F(DPlusAuth, DualStackFallbackPreservesLockedHosts)
{
	ASSERT_TRUE(listenOn(AF_INET)) << "The fallback directory should listen only on IPv4.";
	cache.updateHost("REF001 G", {CIPAddress("2001:db8:1234:5678::1")}, DP_DPLUS, true);
	TestAuthenticator client("F5ZEE", "F5ZEE  G", "127.0.0.1", "::1", true, &cache);
	ASSERT_TRUE(exchange(client, "localhost", packet({entry("REF001", "192.0.2.1")})))
		<< "An IPv4 listener should remain reachable when IPv6 is preferred.";
	std::unique_ptr<CGatewayData> locked(cache.findGateway("REF001 G"));
	ASSERT_NE(locked, nullptr) << "The custom locked host should remain in the cache.";
	EXPECT_EQ(locked->getAddress6(), CIPAddress("2001:db8:1234:5678::1")) << "The directory should preserve a locked custom IPv6 address.";
}

TEST_F(DPlusAuth, RejectsIncompleteDirectory)
{
	ASSERT_TRUE(listenOn(AF_INET)) << "The directory should listen on loopback.";
	TestAuthenticator client("F5ZEE", "F5ZEE  G", "127.0.0.1", "", false, &cache);
	EXPECT_FALSE(exchange(client, "127.0.0.1", {})) << "EOF without a directory should not count as registration.";
	EXPECT_FALSE(exchange(client, "127.0.0.1", {1U, 0xC0U})) << "A packet shorter than its length field should be rejected.";
	auto reply = packet({entry("REF001", "192.0.2.1")});
	reply.push_back(34U);
	reply.push_back(0xC0U);
	EXPECT_FALSE(exchange(client, "127.0.0.1", reply)) << "A missing packet body should fail the directory download.";
	EXPECT_EQ(cache.findGateway("REF001 G"), nullptr) << "A truncated download should not publish partial results.";
}
}
