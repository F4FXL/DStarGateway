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

#include "DRATSServer.h"
#include "TCPReaderWriterClient.h"
#include <gtest/gtest.h>
#include <chrono>
#include <netinet/in.h>
#include <unistd.h>
#include <thread>

namespace {
using namespace std::chrono_literals;

class RadioEcho : public IRepeaterCallback {
public:
	CDRATSServer* server = nullptr;

	bool process(CHeaderData& header, DIRECTION direction, AUDIO_SOURCE source) override
	{
		EXPECT_EQ(direction, DIR_INCOMING) << "D-RATS should inject an incoming header.";
		EXPECT_EQ(source, AS_DRATS) << "The header should identify the D-RATS source.";
		EXPECT_EQ(header.getMyCall2(), "DATA") << "D-RATS should keep the DATA suffix.";
		server->writeHeader(header);
		return true;
	}

	bool process(CAMBEData& frame, DIRECTION, AUDIO_SOURCE source) override
	{
		EXPECT_EQ(source, AS_DRATS) << "The AMBE frames should use the D-RATS source.";
		server->writeData(frame);
		return true;
	}
};

void roundTrip(CTCPReaderWriterClient& client)
{
	const unsigned char first[] = "A\0B[EO";
	const unsigned char last[] = "B]";
	ASSERT_TRUE(client.write(first, sizeof(first) - 1U)) << "The first fragment should reach the server.";
	unsigned char reply[64];
	ASSERT_EQ(client.read(reply, sizeof(reply), 0U, 150U), 0) << "An incomplete block must wait for [EOB].";
	ASSERT_TRUE(client.write(last, sizeof(last) - 1U)) << "The final fragment should complete [EOB].";
	std::string result;
	while (result.size() < 8U) {
		const int count = client.read(reply, sizeof(reply), 2U);
		ASSERT_GT(count, 0) << "The simulated radio should return the encoded slow data.";
		result.append(reinterpret_cast<char*>(reply), count);
	}
	EXPECT_EQ(result, std::string("A\0B[EOB]", 8U)) << "Binary contents and the split end marker must survive.";
}

int receive(CTCPReaderWriterServer& server)
{
	unsigned char byte;
	for (int i = 0; i < 200; ++i) {
		const int n = server.read(&byte, 1U, 0U);
		if (n != 0)
			return n < 0 ? -1 : byte;
		std::this_thread::sleep_for(5ms);
	}
	return 0;
}

TEST(DRATS, LegacyIPv4)
{
	RadioEcho radio;
	CDRATSServer server("127.0.0.1", 0U, "F5ZEE  B", &radio);
	radio.server = &server;
	ASSERT_TRUE(server.open()) << "The original IPv4 constructor should remain usable.";
	CTCPReaderWriterClient client("127.0.0.1", server.getPort());
	ASSERT_TRUE(client.open()) << "The legacy client should connect over IPv4.";
	roundTrip(client);
	server.close();
	server.close();
}

TEST(DRATS, InvalidBindings)
{
	CTCPReaderWriterServer none("", "", 0U), wrong("::1", "", 0U), invalid("127.0.0.1", "", 65536U);
	EXPECT_FALSE(none.start()) << "Two disabled address families must not expose a wildcard listener.";
	EXPECT_FALSE(wrong.start()) << "An IPv6 literal in the IPv4 field must fail.";
	EXPECT_FALSE(invalid.start()) << "An invalid TCP port must not wrap to zero.";
}

class DRATSIPv6 : public ::testing::Test {
protected:
	void SetUp() override
	{
		const int fd = ::socket(AF_INET6, SOCK_STREAM, 0);
		sockaddr_in6 address{};
		address.sin6_family = AF_INET6;
		address.sin6_addr = in6addr_loopback;
		const bool available = fd >= 0 && ::bind(fd, reinterpret_cast<sockaddr*>(&address), sizeof(address)) == 0;
		if (fd >= 0)
			::close(fd);
		if (!available)
			GTEST_SKIP() << "IPv6 loopback is unavailable.";
	}
};

TEST_F(DRATSIPv6, DualStackRadio)
{
	RadioEcho radio;
	CDRATSServer server("127.0.0.1", "::1", 0U, "F5ZEE  B", &radio);
	radio.server = &server;
	ASSERT_TRUE(server.open()) << "Both families should listen on one repeater port.";
	CTCPReaderWriterClient client("::1", server.getPort(), "", "::1", true);
	ASSERT_TRUE(client.open()) << "IPv6 should reach the D-RATS radio bridge.";
	roundTrip(client);
}

TEST_F(DRATSIPv6, OneClientAndFamilyChange)
{
	CTCPReaderWriterServer server("127.0.0.1", "::1", 0U);
	ASSERT_TRUE(server.start()) << "Both listeners should open.";
	const auto port = server.getPort();
	CTCPReaderWriterClient first("127.0.0.1", port), other("::1", port, "", "::1", true);
	const unsigned char message[] = "AB";
	ASSERT_TRUE(first.open()) << "IPv4 should connect on the chosen port.";
	ASSERT_TRUE(first.write(message, 1U)) << "The first session should write.";
	ASSERT_EQ(receive(server), 'A') << "The first session should be active.";
	ASSERT_TRUE(other.open()) << "The second handshake should reach the IPv6 listener.";
	unsigned char byte;
	EXPECT_LT(other.read(&byte, 1U, 2U), 0) << "A simultaneous second client should be closed.";
	other.close();
	ASSERT_TRUE(first.write(message + 1U, 1U)) << "The first session should still be writable.";
	EXPECT_EQ(receive(server), 'B') << "A second client must not replace the first.";
	first.close();
	ASSERT_EQ(receive(server), -1) << "EOF should mark the end of the IPv4 session.";
	ASSERT_TRUE(other.open()) << "The same port should now accept IPv6.";
	ASSERT_TRUE(other.write(message, 1U)) << "The new session should send its own bytes.";
	EXPECT_EQ(receive(server), 'A') << "IPv6 should work after IPv4 disconnects.";
	server.stop();
	ASSERT_TRUE(server.start()) << "The listener should restart after a clean stop.";
}

TEST_F(DRATSIPv6, PartialBlockDoesNotCrossSessions)
{
	RadioEcho radio;
	CDRATSServer server("127.0.0.1", "::1", 0U, "F5ZEE  B", &radio);
	radio.server = &server;
	ASSERT_TRUE(server.open()) << "The dual-stack radio bridge should open.";
	CTCPReaderWriterClient first("127.0.0.1", server.getPort());
	ASSERT_TRUE(first.open()) << "The first connection should use IPv4.";
	const unsigned char incomplete[] = "unfinished";
	ASSERT_TRUE(first.write(incomplete, sizeof(incomplete) - 1U)) << "Queue a partial block before disconnecting.";
	first.close();

	const unsigned char blocks[] = "B[EOB]C[EOB]";
	std::string result;
	// Allow the radio worker to observe EOF before a new session is accepted.
	for (int attempt = 0; attempt < 10 && result.empty(); ++attempt) {
		std::this_thread::sleep_for(50ms);
		CTCPReaderWriterClient next("::1", server.getPort(), "", "::1", true);
		ASSERT_TRUE(next.open()) << "The IPv6 listener should remain available.";
		if (!next.write(blocks, sizeof(blocks) - 1U))
			continue;
		while (result.size() < sizeof(blocks) - 1U) {
			unsigned char reply[64];
			const int len = next.read(reply, sizeof(reply), 2U);
			if (len <= 0)
				break;
			result.append(reinterpret_cast<char*>(reply), len);
		}
	}
	EXPECT_EQ(result, "B[EOB]C[EOB]") << "Both complete IPv6 blocks should arrive without the IPv4 fragment.";
}

TEST(DRATS, UnavailableIPv6KeepsIPv4)
{
	CTCPReaderWriterServer server("127.0.0.1", "2001:db8::35", 0U);
	ASSERT_TRUE(server.start()) << "An unavailable secondary address should leave IPv4 enabled.";
	CTCPReaderWriterClient client("127.0.0.1", server.getPort());
	ASSERT_TRUE(client.open()) << "IPv4 should remain reachable after fallback.";
}

TEST_F(DRATSIPv6, BindConflictRollsBack)
{
	CTCPReaderWriterServer occupied("", "::1", 0U);
	ASSERT_TRUE(occupied.start()) << "Reserve an IPv6-only port.";
	CTCPReaderWriterServer both("127.0.0.1", "::1", occupied.getPort());
	EXPECT_FALSE(both.start()) << "Port conflicts should not silently disable IPv6.";
	CTCPReaderWriterServer v4("127.0.0.1", occupied.getPort());
	EXPECT_TRUE(v4.start()) << "The failed dual bind should release its IPv4 port.";
}
}
