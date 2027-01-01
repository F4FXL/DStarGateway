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

#include "APRSISHandlerThread.h"
#include "IPAddress.h"
#include <algorithm>
#include <gtest/gtest.h>
#include <arpa/inet.h>
#include <poll.h>
#include <unistd.h>
#include <chrono>
#include <thread>

namespace {
using namespace std::chrono_literals;

class APRSIS : public ::testing::Test, public IReadAPRSFrameCallback {
protected:
	int listener = -1;
	int fallbackListener = -1;
	int peer = -1;
	unsigned short port = 0;
	std::atomic<bool> received{false};

	~APRSIS() override
	{
		if (peer >= 0)
			::close(peer);
		if (listener >= 0)
			::close(listener);
		if (fallbackListener >= 0)
			::close(fallbackListener);
	}

	bool listenOn(int family, unsigned short requestedPort = 0U)
	{
		listener = ::socket(family, SOCK_STREAM, 0);
		if (listener < 0)
			return false;
		if (family == AF_INET6) {
			sockaddr_in6 address{};
			address.sin6_family = AF_INET6;
			address.sin6_port = htons(requestedPort);
			address.sin6_addr = in6addr_loopback;
			socklen_t size = sizeof(address);
			auto* raw = reinterpret_cast<sockaddr*>(&address);
			if (::bind(listener, raw, size) || ::getsockname(listener, raw, &size))
				return false;
			port = ntohs(address.sin6_port);
		} else {
			sockaddr_in address{};
			address.sin_family = AF_INET;
			address.sin_port = htons(requestedPort);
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

	void readAPRSFrame(CAPRSFrame& frame) override
	{
		received = frame.getSource() == "F4FXL-9" && frame.getType() == APFT_STATUS &&
		           frame.getBody().find(">Ready") == 0;
	}

	bool dualStackLocalhost() const
	{
		const auto addresses = CIPAddress::resolve("localhost");
		return std::find(addresses.begin(), addresses.end(), CIPAddress("127.0.0.1")) != addresses.end() &&
		       std::find(addresses.begin(), addresses.end(), CIPAddress("::1")) != addresses.end();
	}

	void exchange(const std::string& host, const std::string& local4, const std::string& local6,
	              int reconnectFamily = AF_UNSPEC)
	{
		CAPRSISHandlerThread client("F5ZEE  G", "12345", local4, local6, true, host, port, "b/F4FXL-9");
		client.addReadAPRSCallback(this);
		ASSERT_TRUE(client.start()) << "The APRS-IS worker should start.";
		struct Stop {
			CAPRSISHandlerThread& client;
			~Stop() { client.stop(); }
		} stop{client};
		ASSERT_TRUE(acceptClient()) << "The APRS-IS worker should connect to the loopback server.";
		ASSERT_TRUE(sendText("# Local server\r\n")) << "The client should receive a login banner.";
		const auto login = readLine();
		EXPECT_EQ(login.find("User F5ZEE-G pass 12345 vers "), 0U) << "The login should preserve the gateway SSID and passcode.";
		EXPECT_NE(login.find(" filter b/F4FXL-9\r\n"), std::string::npos) << "The filter should precede the login CRLF.";
		ASSERT_TRUE(sendText("# logresp F5ZEE-G verified, server LOCAL\r\n# keepalive\r\nF4FXL-9>APRS:>Ready\r\n"))
			<< "The local server should send the login reply, keepalive and status in one write.";
		for (int i = 0; i < 200 && !received; ++i)
			std::this_thread::sleep_for(10ms);
		EXPECT_TRUE(received) << "The status following the login response should reach the APRS callback.";
		ASSERT_TRUE(client.isConnected()) << "The worker should stay connected after a keepalive.";
		CAPRSFrame frame("F5ZEE-G", "APRS", {"TCPIP*"}, ">Online", APFT_STATUS);
		client.write(frame);
		ASSERT_TRUE(sendText("# tick\r\n")) << "The worker should resume after the next server comment.";
		EXPECT_EQ(readLine(), "F5ZEE-G>APRS,TCPIP*:>Online\r\n") << "Exactly one CRLF should terminate the transmitted frame.";

		if (reconnectFamily == AF_INET) {
			// Remove IPv6 and offer only IPv4 on the same port.
			::close(listener);
			ASSERT_TRUE(listenOn(AF_INET, port)) << "IPv4 should take over the APRS-IS port.";
		} else if (reconnectFamily == AF_INET6) {
			// Keep IPv4 available to prove that IPv6 is preferred again.
			fallbackListener = listener;
			if (!listenOn(AF_INET6, port))
				GTEST_SKIP() << "IPv6 loopback is unavailable on the APRS-IS port.";
		}
		::close(peer);
		peer = -1;
		for (int i = 0; i < 200 && client.isConnected(); ++i)
			std::this_thread::sleep_for(10ms);
		ASSERT_FALSE(client.isConnected()) << "Closing the server connection should clear the APRS status.";
		for (int i = 0; i < 10; ++i) {
			client.clock(61000U);
			pollfd fd{listener, POLLIN, 0};
			if (::poll(&fd, 1, 150) > 0)
				break;
		}
		ASSERT_TRUE(acceptClient()) << "The reconnect timer should start a fresh APRS-IS connection.";
		ASSERT_TRUE(sendText("# New session\r\n")) << "The new session should receive its own banner.";
		EXPECT_EQ(readLine(), login) << "Reconnection should resend the same login and filter.";
		ASSERT_TRUE(sendText("# logresp F5ZEE-G verified, server LOCAL\r\n")) << "The new login should receive a reply.";
	}
};

TEST_F(APRSIS, IPv4ExchangeAndReconnect)
{
	ASSERT_TRUE(listenOn(AF_INET)) << "The test server should listen on 127.0.0.1.";
	exchange("127.0.0.1", "127.0.0.1", "");
}

TEST_F(APRSIS, IPv6ExchangeAndReconnect)
{
	if (!listenOn(AF_INET6))
		GTEST_SKIP() << "IPv6 loopback is unavailable.";
	exchange("::1", "", "::1");
}

TEST_F(APRSIS, UnavailableIPv6SourceKeepsIPv4Working)
{
	if (!dualStackLocalhost())
		GTEST_SKIP() << "localhost must resolve to both loopback addresses.";
	ASSERT_TRUE(listenOn(AF_INET)) << "The APRS-IS server should listen on IPv4.";
	// An unscoped link-local source cannot be bound, even if the kernel supports IPv6.
	exchange("localhost", "127.0.0.1", "fe80::1");
}

TEST_F(APRSIS, ReconnectFromIPv6ToIPv4)
{
	if (!dualStackLocalhost() || !listenOn(AF_INET6))
		GTEST_SKIP() << "Dual-stack localhost and IPv6 loopback are required.";
	exchange("localhost", "127.0.0.1", "::1", AF_INET);
}

TEST_F(APRSIS, RetryPreferredIPv6AfterIPv4Fallback)
{
	if (!dualStackLocalhost())
		GTEST_SKIP() << "localhost must resolve to both loopback addresses.";
	ASSERT_TRUE(listenOn(AF_INET)) << "Only IPv4 should be available on the first attempt.";
	exchange("localhost", "127.0.0.1", "::1", AF_INET6);
}

TEST_F(APRSIS, DualStackFallsBackToIPv4)
{
	ASSERT_TRUE(listenOn(AF_INET)) << "Only an IPv4 listener should be available.";
	CTCPReaderWriterClient client("localhost", port, "127.0.0.1", "::1", true);
	ASSERT_TRUE(client.open()) << "The IPv4 candidate should be tried after an IPv6 refusal.";
	ASSERT_TRUE(acceptClient()) << "The connection should reach the IPv4 listener.";
	EXPECT_TRUE(client.writeLine("hello")) << "The fallback connection should allow writes.";
	EXPECT_EQ(readLine(), "hello\n") << "The legacy line writer should still add a missing newline.";
}

TEST_F(APRSIS, LegacyBinaryClientAndAcceptedSocket)
{
	ASSERT_TRUE(listenOn(AF_INET)) << "The legacy server should accept an IPv4 connection.";
	CTCPReaderWriterClient client;
	ASSERT_TRUE(client.open("127.0.0.1", port)) << "The IPv4 open overload should still work.";
	ASSERT_TRUE(acceptClient()) << "The test server should accept the legacy connection.";
	CTCPReaderWriterClient server(peer);
	peer = -1; // The server wrapper now owns the accepted descriptor.
	unsigned char buffer[4] = {};
	EXPECT_EQ(server.read(buffer, sizeof(buffer), 0U), 0) << "D-RATS polling should return immediately without data.";
	EXPECT_EQ(server.read(buffer, sizeof(buffer), 0U, 10U), 0) << "An idle binary read should time out.";
	const unsigned char bytes[] = {0x42, 0x00, 0xff};
	ASSERT_TRUE(client.write(bytes, sizeof(bytes))) << "The TCP client should send binary data including a zero byte.";
	unsigned int offset = 0U;
	while (offset < sizeof(bytes)) {
		const int count = server.read(buffer + offset, sizeof(bytes) - offset, 1U);
		ASSERT_GT(count, 0) << "The accepted socket should receive the remaining binary payload.";
		offset += count;
	}
	EXPECT_EQ(buffer[0], 0x42U) << "The first byte should be 0x42.";
	EXPECT_EQ(buffer[1], 0U) << "The embedded zero byte should survive TCP transport.";
	EXPECT_EQ(buffer[2], 0xffU) << "The final byte should be 0xff.";
	ASSERT_TRUE(server.write(bytes, sizeof(bytes))) << "The accepted socket should also send binary replies.";
	ASSERT_EQ(client.read(buffer, sizeof(buffer), 1U), 3) << "The client should receive the three-byte reply.";
	server.close();
	EXPECT_EQ(client.read(buffer, sizeof(buffer), 1U), -2) << "Closing the accepted socket should signal EOF.";
}

TEST_F(APRSIS, RejectsIncompatibleBindings)
{
	ASSERT_TRUE(listenOn(AF_INET)) << "An IPv4 listener should be available for the negative test.";
	CTCPReaderWriterClient client("127.0.0.1", port, "", "::1", false);
	EXPECT_FALSE(client.open()) << "An IPv6-only configuration should never connect over IPv4.";
	CTCPReaderWriterClient invalid("127.0.0.1", port, "::1", "", false);
	EXPECT_FALSE(invalid.open()) << "An invalid IPv4 bind must not silently become a wildcard.";
}

TEST_F(APRSIS, PartialLinesSurviveTimeouts)
{
	ASSERT_TRUE(listenOn(AF_INET)) << "The test peer should listen on IPv4 loopback.";
	CTCPReaderWriterClient client("127.0.0.1", port);
	ASSERT_TRUE(client.open()) << "The legacy constructor should still connect over IPv4.";
	ASSERT_TRUE(acceptClient()) << "The listener should accept the TCP connection.";
	ASSERT_TRUE(sendText("part")) << "The first fragment should be delivered.";
	std::string line;
	EXPECT_EQ(client.readLine(line, 0U), 0) << "A fragment without a newline should time out.";
	EXPECT_TRUE(line.empty()) << "A partial line should not reach the APRS parser.";
	ASSERT_TRUE(sendText("ial\r\nnext\n")) << "The next write should complete the first line and add another.";
	EXPECT_EQ(client.readLine(line, 1U), 9) << "The reassembled line should contain nine bytes.";
	EXPECT_EQ(line, "partial\r\n") << "The first fragment should survive the timeout.";
	EXPECT_EQ(client.readLine(line, 1U), 5) << "The second line should remain available.";
	EXPECT_EQ(line, "next\n") << "The second read should return only the next line.";
	::close(peer);
	peer = -1;
	EXPECT_EQ(client.readLine(line, 1U), -2) << "Orderly peer shutdown should retain the legacy EOF result.";
}
}
