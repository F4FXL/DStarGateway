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
#include "IRCDDBApp.h"
#include <memory>
#include <gtest/gtest.h>
#include <arpa/inet.h>
#include <poll.h>
#include <unistd.h>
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

TEST(IRCDDBTransport, IndependentNetworksAndFragmentedIPv6Prefix)
{
	IRCListener v4, v6;
	ASSERT_TRUE(v4.listenOn(AF_INET)) << "IPv4 loopback server must listen.";
	ASSERT_TRUE(v6.listenOn(AF_INET6)) << "IPv6 loopback server must listen.";
	IRCDDBApp app4("#dstar"), app6("#dstar");
	app6.setCurrentNick("test-6");
	IRCClient a(&app4, "#dstar", "127.0.0.1", v4.port, "TEST-4", "four", "", "127.0.0.1", "", true);
	IRCClient b(&app6, "#dstar", "::1", v6.port, "TEST-6", "six", "", "", "::1", false);
	a.startWork();
	b.startWork();
	ASSERT_TRUE(v4.acceptClient()) << "IPv4-only IRC should connect despite IPv6 preference.";
	ASSERT_TRUE(v6.acceptClient()) << "IPv6-only IRC should connect despite IPv4 preference.";
	EXPECT_EQ("PASS :four\r\n", v4.readLine()) << "IPv4 must use its own password.";
	EXPECT_EQ("NICK :test-4\r\n", v4.readLine()) << "IPv4 must use its own nickname.";
	EXPECT_EQ("PASS :six\r\n", v6.readLine()) << "IPv6 must use its own password.";
	EXPECT_EQ("NICK :test-6\r\n", v6.readLine()) << "IPv6 must use its own nickname.";
	ASSERT_TRUE(v6.sendText(":peer!user@2001:db8:")) << "Send the first half of a synthetic IPv6 prefix.";
	std::this_thread::sleep_for(120ms);
	ASSERT_TRUE(v6.sendText(":42 PRIVMSG test-6 :NATTRAVERSAL_G2\r\nPING :six\r\n")) << "Complete the prefix and send a second command.";
	ASSERT_TRUE(v4.sendText("PING :four\r\n")) << "IPv4 must remain usable.";
	EXPECT_EQ("PONG :four\r\n", v4.readLine()) << "The IPv4 token must return on IPv4.";
	EXPECT_EQ("PONG :six\r\n", v6.readLine()) << "The IPv6 token must return on IPv6.";
	std::unique_ptr<IRCMessage> msg(app6.getReplyMessage());
	ASSERT_NE(nullptr, msg) << "The fragmented query should reach the ircDDB application.";
	EXPECT_EQ("NATTRAVERSAL_G2", msg->getCommand()) << "Preserve the NAT traversal command.";
	ASSERT_EQ(1, msg->getParamCount()) << "The complete address is one parameter.";
	EXPECT_EQ("2001:db8::42", msg->getParam(0)) << "Keep the compressed IPv6 host intact.";
	EXPECT_EQ(IDRT_NONE, app4.getReplyMessageType()) << "An IPv6 message must not leak to the IPv4 network.";
}

TEST(IRCDDBTransport, FallbackToIPv4)
{
	IRCListener v4;
	ASSERT_TRUE(v4.listenOn(AF_INET)) << "IPv4 fallback listener must start.";
	IRCDDBApp app("#dstar");
	IRCClient client(&app, "#dstar", "localhost", v4.port, "test-1", "local", "", "127.0.0.1", "::1", true);
	client.startWork();
	ASSERT_TRUE(v4.acceptClient()) << "Try IPv4 when the preferred IPv6 endpoint is unavailable.";
	EXPECT_EQ("PASS :local\r\n", v4.readLine()) << "The fallback endpoint should receive registration.";
}

TEST(IRCDDBTransport, DisabledIPv4CannotBeReenabledByEmptyBind)
{
	IRCListener v4;
	ASSERT_TRUE(v4.listenOn(AF_INET)) << "IPv4 listener must start.";
	IRCDDBApp app("#dstar");
	IRCClient client(&app, "#dstar", "127.0.0.1", v4.port, "test-1", "local", "", "", "::1", true);
	client.startWork();
	pollfd fd{v4.listener, POLLIN, 0};
	EXPECT_EQ(0, ::poll(&fd, 1, 750)) << "IPv6-only IRC must never use an IPv4 wildcard.";
	client.stopWork();
}
}
