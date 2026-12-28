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

#include "IRCClient.h"
#include "IRCDDBClient.h"
#include "IRCDDBMultiClient.h"
#include "IRCDDBApp.h"
#include <memory>
#include <gtest/gtest.h>
#include <arpa/inet.h>
#include <poll.h>
#include <unistd.h>
#include <cerrno>
#include <cstring>
#include <chrono>
#include <thread>

namespace {
using namespace std::chrono_literals;

class IRCListener {
public:
	int listener = -1;
	int peer = -1;
	unsigned short port = 0;

	~IRCListener()
	{
		if (peer >= 0)
			::close(peer);
		if (listener >= 0)
			::close(listener);
	}

	bool listenOn(int family)
	{
		listener = ::socket(family, SOCK_STREAM, 0);
		if (listener < 0)
			return false;
		if (family == AF_INET6) {
			sockaddr_in6 address{};
			address.sin6_family = AF_INET6;
			address.sin6_addr = in6addr_loopback;
			socklen_t size = sizeof(address);
			auto* raw = reinterpret_cast<sockaddr*>(&address);
			if (::bind(listener, raw, size) || ::getsockname(listener, raw, &size))
				return false;
			port = ntohs(address.sin6_port);
		} else {
			sockaddr_in address{};
			address.sin_family = AF_INET;
			address.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
			socklen_t size = sizeof(address);
			auto* raw = reinterpret_cast<sockaddr*>(&address);
			if (::bind(listener, raw, size) || ::getsockname(listener, raw, &size))
				return false;
			port = ntohs(address.sin_port);
		}
		return ::listen(listener, 2) == 0;
	}

	bool acceptClient()
	{
		pollfd fd{listener, POLLIN, 0};
		if (::poll(&fd, 1, 3000) <= 0)
			return false;
		peer = ::accept(listener, nullptr, nullptr);
		if (peer < 0)
			return false;
		const timeval timeout{3, 0};
		return ::setsockopt(peer, SOL_SOCKET, SO_RCVTIMEO, &timeout, sizeof(timeout)) == 0;
	}

	bool sendText(const std::string& text)
	{
		return ::send(peer, text.data(), text.size(), MSG_NOSIGNAL) == static_cast<ssize_t>(text.size());
	}

	std::string readLine()
	{
		std::string line;
		char c;
		while (line.size() < 1024U && ::recv(peer, &c, 1, 0) == 1) {
			line += c;
			if (c == '\n')
				break;
		}
		return line;
	}

};

void checkIndependentNetworks(int family)
{
	IRCListener v4, second;
	ASSERT_TRUE(v4.listenOn(AF_INET)) << "IPv4 loopback server must listen.";
	if (!second.listenOn(family)) {
		const int error = errno;
		if (family == AF_INET6 && (error == EAFNOSUPPORT || error == EPROTONOSUPPORT || error == EADDRNOTAVAIL))
			GTEST_SKIP() << "IPv6 loopback unavailable: " << std::strerror(error);
		FAIL() << "Cannot start the second IRC listener: " << std::strerror(error);
	}

	const char* host = family == AF_INET6 ? "::1" : "127.0.0.1";
	const char* bind4 = family == AF_INET ? host : "";
	const char* bind6 = family == AF_INET6 ? host : "";
	const auto secondFlags = family == AF_INET6 ? IPS_IPV6 : IPS_IPV4;
	IRCDDBApp app4("#dstar"), secondApp("#dstar");
	secondApp.setCurrentNick("test-6");
	IRCClient a(&app4, "#dstar", "127.0.0.1", v4.port, "TEST-4", "four", "", "127.0.0.1", "", IPS_IPV4);
	IRCClient b(&secondApp, "#dstar", host, second.port, "TEST-6", "six", "", bind4, bind6, secondFlags);
	a.startWork();
	b.startWork();
	ASSERT_TRUE(v4.acceptClient()) << "IPv4-only IRC should connect despite IPv6 preference.";
	ASSERT_TRUE(second.acceptClient()) << "The second IRC client should connect to its own listener.";
	EXPECT_EQ("PASS :four\r\n", v4.readLine()) << "IPv4 must use its own password.";
	EXPECT_EQ("NICK :test-4\r\n", v4.readLine()) << "IPv4 must use its own nickname.";
	EXPECT_EQ("PASS :six\r\n", second.readLine()) << "The second client must use its own password.";
	EXPECT_EQ("NICK :test-6\r\n", second.readLine()) << "The second client must use its own nickname.";
	ASSERT_TRUE(second.sendText(":peer!user@2001:db8:")) << "Send the first half of a synthetic IPv6 prefix.";
	std::this_thread::sleep_for(120ms);
	ASSERT_TRUE(second.sendText(":42 PRIVMSG test-6 :NATTRAVERSAL_G2\r\nPING :six\r\n")) << "Complete the prefix and send a second command.";
	ASSERT_TRUE(v4.sendText("PING :four\r\n")) << "IPv4 must remain usable.";
	EXPECT_EQ("PONG :four\r\n", v4.readLine()) << "The IPv4 token must return on IPv4.";
	EXPECT_EQ("PONG :six\r\n", second.readLine()) << "The second token must return on its own connection.";
	std::unique_ptr<IRCMessage> msg(secondApp.getReplyMessage());
	ASSERT_NE(nullptr, msg) << "The fragmented query should reach the ircDDB application.";
	EXPECT_EQ("NATTRAVERSAL_G2", msg->getCommand()) << "Preserve the NAT traversal command.";
	ASSERT_EQ(1, msg->getParamCount()) << "The complete address is one parameter.";
	EXPECT_EQ("2001:db8::42", msg->getParam(0)) << "Keep the compressed IPv6 host intact.";
	EXPECT_EQ(IDRT_NONE, app4.getReplyMessageType()) << "The query must not leak to the first network.";
}

TEST(IRCDDBTransport, IndependentNetworksAndFragmentedIPv6Prefix)
{
	checkIndependentNetworks(AF_INET6);
}

TEST(IRCDDBTransport, FragmentedIPv6PrefixOverIPv4)
{
	// An IRC prefix can contain an IPv6 address even on an IPv4 connection.
	checkIndependentNetworks(AF_INET);
}

TEST(IRCDDBTransport, UnavailableIPv6NetworkDoesNotBlockIPv4Login)
{
	IRCListener v4;
	ASSERT_TRUE(v4.listenOn(AF_INET)) << "The IPv4 server should listen on loopback.";
	// A link-local source without a scope cannot bind. Both clients use the same gateway settings.
	auto client = [&](const std::string& host) {
		return new CIRCDDBClient(host, v4.port, "TEST", "local", "", "127.0.0.1", "fe80::1", true, true);
	};
	CIRCDDBMultiClient networks({client("::1"), client("127.0.0.1")});
	ASSERT_TRUE(networks.open()) << "Both independent client threads should start.";
	EXPECT_TRUE(v4.acceptClient()) << "The IPv4 network must accept the gateway despite the IPv6 failure.";
	if (v4.peer >= 0) {
		EXPECT_EQ("PASS :local\r\n", v4.readLine()) << "IRC registration should proceed on IPv4.";
	}
	networks.close();
}

TEST(IRCDDBTransport, FallbackToIPv4)
{
	IRCListener v4;
	ASSERT_TRUE(v4.listenOn(AF_INET)) << "IPv4 fallback listener must start.";
	IRCDDBApp app("#dstar");
	IRCClient client(&app, "#dstar", "localhost", v4.port, "test-1", "local", "", "127.0.0.1", "::1", IPS_DUAL_PREFER_IPV6);
	client.startWork();
	ASSERT_TRUE(v4.acceptClient()) << "Try IPv4 when the preferred IPv6 endpoint is unavailable.";
	EXPECT_EQ("PASS :local\r\n", v4.readLine()) << "The fallback endpoint should receive registration.";
}

TEST(IRCDDBTransport, DisabledIPv4CannotBeReenabledByEmptyBind)
{
	IRCListener v4;
	ASSERT_TRUE(v4.listenOn(AF_INET)) << "IPv4 listener must start.";
	IRCDDBApp app("#dstar");
	IRCClient client(&app, "#dstar", "127.0.0.1", v4.port, "test-1", "local", "", "", "::1", IPS_IPV6);
	client.startWork();
	pollfd fd{v4.listener, POLLIN, 0};
	EXPECT_EQ(0, ::poll(&fd, 1, 750)) << "IPv6-only IRC must never use an IPv4 wildcard.";
	client.stopWork();
}

TEST(IRCDDBTransport, MaskedHostDoesNotRemoveAnActiveGateway)
{
	IRCDDBApp app("#dstar");
	app.userJoin("f5zow-1", "f5zow", "masked.example");
	EXPECT_EQ(IDRT_NONE, app.getReplyMessageType());
	app.userJoin("f5zow-2", "f5zow", "2001:db8::1");
	ASSERT_EQ(IDRT_GATEWAY, app.getReplyMessageType());
	std::unique_ptr<IRCMessage> reply(app.getReplyMessage());
	ASSERT_NE(reply, nullptr);
	EXPECT_EQ(reply->getParam(1), "2001:db8::1");
}

TEST(IRCDDBTransport, UnsupportedReflectorsReturnNegativeReply)
{
	IRCDDBApp app("#dstar");
	for (const std::string& call : {std::string("DCS208 A"), std::string("REF001 C"), std::string("XLX208 B")}) {
		SCOPED_TRACE(call);
		ASSERT_TRUE(app.findRepeater(call));
		ASSERT_EQ(IDRT_REPEATER, app.getReplyMessageType());
		std::unique_ptr<IRCMessage> reply(app.getReplyMessage());
		ASSERT_NE(nullptr, reply);
		ASSERT_EQ(3, reply->getParamCount());
		EXPECT_EQ(call, reply->getParam(0));
		EXPECT_TRUE(reply->getParam(1).empty()) << "An unsupported reflector has no gateway.";
		EXPECT_TRUE(reply->getParam(2).empty()) << "An unsupported reflector must not yield a DExtra address.";
	}
}
}
