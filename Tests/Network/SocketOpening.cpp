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

#include "CCSProtocolHandler.h"
#include "DCSProtocolHandlerPool.h"
#include "DExtraProtocolHandlerPool.h"
#include "DPlusProtocolHandlerPool.h"
#include "G2ProtocolHandlerPool.h"
#include <gtest/gtest.h>
#include <array>
#include <unistd.h>

namespace {
TEST(SocketOpening, LegacyDefaultIsIPv4Only)
{
	CUDPReaderWriter socket;
	ASSERT_TRUE(socket.open());
	EXPECT_TRUE(socket.isIPv4Open());
	EXPECT_FALSE(socket.isIPv6Open());
	socket.close();
	EXPECT_FALSE(socket.isIPv4Open());
	EXPECT_FALSE(socket.isIPv6Open());
}

TEST(SocketOpening, InvalidSettingsNeverEnableFallback)
{
	EXPECT_FALSE(CUDPReaderWriter("127.0.0.1", "invalid", 0).openWithIPv4Fallback());
	EXPECT_FALSE(CUDPReaderWriter("", "", 0).openWithIPv4Fallback());
	EXPECT_FALSE(CUDPReaderWriter("::1", "127.0.0.1", 0).openWithIPv4Fallback());
	EXPECT_FALSE(CUDPReaderWriter("127.0.0.1", "::1", 65536).openWithIPv4Fallback());
}

TEST(SocketOpening, UnavailableIPv6IsOptionalOnlyWhenRequested)
{
	// An unassigned documentation prefix simulates a missing bind address.
	const char* missing = "2001:db8:ffff:ffff::35";
	CUDPReaderWriter socket("127.0.0.1", missing, 0);
	if (socket.open())
		GTEST_SKIP() << "Non-local binding enabled or test address configured";
	EXPECT_FALSE(socket.isIPv4Open());
	EXPECT_FALSE(socket.isIPv6Open());
	ASSERT_TRUE(socket.openWithIPv4Fallback());
	ASSERT_TRUE(socket.isIPv4Open());
	EXPECT_FALSE(socket.isIPv6Open());
	unsigned char data = 1;
	ASSERT_TRUE(socket.write(&data, 1, CIPEndpoint(CIPAddress("127.0.0.1"), socket.getPort())));
	CIPEndpoint sender;
	EXPECT_EQ(socket.read(&data, 1, sender), 1);
	EXPECT_EQ(sender.getPort(), socket.getPort());
	CUDPReaderWriter only6("", missing, 0);
	EXPECT_FALSE(only6.openWithIPv4Fallback());
	EXPECT_FALSE(only6.isIPv4Open());
}

// Independent, exclusive loopback binds verify what the pools actually opened.
class SocketOpeningIPv6 : public ::testing::Test {
protected:
	unsigned short port = 0;

	void SetUp() override
	{
		int fd = ::socket(AF_INET6, SOCK_DGRAM, 0);
		if (fd < 0 && (errno == EAFNOSUPPORT || errno == EPROTONOSUPPORT))
			GTEST_SKIP() << "IPv6 unavailable";
		ASSERT_GE(fd, 0);
		sockaddr_in6 addr{};
		addr.sin6_family = AF_INET6;
		addr.sin6_addr = in6addr_loopback;
		auto* raw = reinterpret_cast<sockaddr*>(&addr);
		socklen_t size = sizeof(addr);
		int result = ::bind(fd, raw, size);
		int error = errno;
		if (result == 0)
			result = ::getsockname(fd, raw, &size);
		::close(fd);
		if (result < 0 && error == EADDRNOTAVAIL)
			GTEST_SKIP() << "IPv6 loopback unavailable";
		ASSERT_EQ(result, 0);
		port = ntohs(addr.sin6_port);
		ASSERT_NE(port, 0);
	}

	int probe6(unsigned short number)
	{
		int fd = ::socket(AF_INET6, SOCK_DGRAM, 0);
		if (fd < 0)
			return errno;
		sockaddr_in6 addr{};
		addr.sin6_family = AF_INET6;
		addr.sin6_addr = in6addr_loopback;
		addr.sin6_port = htons(number);
		int error = ::bind(fd, reinterpret_cast<sockaddr*>(&addr), sizeof(addr)) == 0 ? 0 : errno;
		::close(fd);
		return error;
	}

	template<class Pool> void checkPool()
	{
		Pool pool(port, "127.0.0.1", "::1");
		ASSERT_NE(pool.getIncomingHandler(), nullptr);
		EXPECT_EQ(probe6(port), EADDRINUSE);
		auto* outgoing = pool.getHandler();
		ASSERT_NE(outgoing, nullptr);
		auto outgoingPort = outgoing->getPort();
		EXPECT_EQ(probe6(outgoingPort), EADDRINUSE);
		pool.release(outgoing);
		EXPECT_EQ(probe6(outgoingPort), 0);
		pool.close();
		EXPECT_EQ(probe6(port), 0);
	}
};

TEST_F(SocketOpeningIPv6, DCS) { checkPool<CDCSProtocolHandlerPool>(); }
TEST_F(SocketOpeningIPv6, DExtra) { checkPool<CDExtraProtocolHandlerPool>(); }
TEST_F(SocketOpeningIPv6, DPlus) { checkPool<CDPlusProtocolHandlerPool>(); }

TEST_F(SocketOpeningIPv6, G2)
{
	CG2ProtocolHandlerPool pool(port, "127.0.0.1", "::1");
	ASSERT_TRUE(pool.open());
	EXPECT_EQ(probe6(port), EADDRINUSE);
	pool.close();
	EXPECT_EQ(probe6(port), 0);
}

TEST_F(SocketOpeningIPv6, ConflictRollsBackBothFamilies)
{
	CUDPReaderWriter occupied("::1", 0);
	ASSERT_TRUE(occupied.open());
	CUDPReaderWriter socket("127.0.0.1", "::1", occupied.getPort());
	EXPECT_FALSE(socket.openWithIPv4Fallback());
	EXPECT_FALSE(socket.isIPv4Open());
	EXPECT_FALSE(socket.isIPv6Open());
	occupied.close();
	ASSERT_TRUE(socket.openWithIPv4Fallback());
	EXPECT_TRUE(socket.isIPv4Open());
	EXPECT_TRUE(socket.isIPv6Open());
}

TEST_F(SocketOpeningIPv6, G2SendsAMBEToIPv6Endpoint)
{
	CG2ProtocolHandlerPool pool(port, "", "::1");
	ASSERT_TRUE(pool.open());
	CUDPReaderWriter receiver("::1", 0);
	ASSERT_TRUE(receiver.open());
	CAMBEData frame;
	unsigned char payload[DV_FRAME_LENGTH_BYTES] = {0x42};
	frame.setData(payload, sizeof(payload));
	frame.setDestination(CIPEndpoint(CIPAddress("::1"), receiver.getPort()));
	EXPECT_TRUE(pool.writeAMBE(frame));

	unsigned char raw[40] = {};
	CIPEndpoint sender;
	EXPECT_EQ(receiver.read(raw, sizeof(raw), sender), 27);
	EXPECT_EQ(sender, CIPEndpoint(CIPAddress("::1"), port));
	EXPECT_EQ(raw[15], 0x42);
	pool.close();
}

TEST_F(SocketOpeningIPv6, CCSDualStack)
{
	CCCSProtocolHandler handler(port, "127.0.0.1", "::1");
	ASSERT_TRUE(handler.open());
	for (const char* address : {"::1", "127.0.0.1"}) {
		CUDPReaderWriter client(address, 0);
		ASSERT_TRUE(client.open());
		const CIPEndpoint source(CIPAddress(address), client.getPort());
		const CIPEndpoint target(CIPAddress(address), port);
		unsigned char raw[100] = {};
		CPollData request("F5ZEE  B", target);
		ASSERT_TRUE(client.write(raw, request.getCCSData(raw, sizeof(raw)), target));
		ASSERT_EQ(handler.read(), CT_POLL);
		std::unique_ptr<CPollData> poll(handler.readPoll());
		ASSERT_TRUE(poll);
		EXPECT_EQ(poll->getDestination(), source);
		EXPECT_EQ(poll->getMyPort(), port);
		ASSERT_TRUE(handler.writePoll(*poll));
		CIPEndpoint sender;
		ASSERT_EQ(client.read(raw, sizeof(raw), sender), 25);
		EXPECT_EQ(sender, target);

		CHeardData heard;
		heard.setDestination(source);
		ASSERT_TRUE(handler.writeHeard(heard));
		ASSERT_EQ(client.read(raw, sizeof(raw), sender), 100);
		EXPECT_EQ(sender, target);
		ASSERT_TRUE(client.write(raw, 100U, target));
		ASSERT_EQ(handler.read(), CT_DATA);
		std::unique_ptr<CAMBEData> audio(handler.readData());
		ASSERT_TRUE(audio);
		EXPECT_EQ(audio->getDestination(), source);
		EXPECT_EQ(audio->getHeader().getDestination(), source);
	}
	handler.close();
}

TEST(SocketOpening, CCSIPv4AndIcomHeard)
{
	CCCSProtocolHandler handler(0, "127.0.0.1");
	ASSERT_TRUE(handler.open());
	ASSERT_NE(handler.getPort(), 0U);
	CUDPReaderWriter client("127.0.0.1", 0);
	ASSERT_TRUE(client.open());
	const CIPEndpoint target(CIPAddress("127.0.0.1"), handler.getPort());
	const unsigned char message[20] = "DTMF_CALL:F5ZEE  B";
	ASSERT_TRUE(client.write(message, sizeof(message), target));
	ASSERT_EQ(handler.read(), CT_MISC);
	std::unique_ptr<CCCSData> data(handler.readMisc());
	ASSERT_TRUE(data);
	EXPECT_EQ(data->getMyPort(), handler.getPort());
	EXPECT_EQ(data->getDestination(), CIPEndpoint(CIPAddress("127.0.0.1"), client.getPort()));

	CHeardData heard;
	std::array<unsigned char, 26> raw;
	raw.fill('A');
	ASSERT_TRUE(heard.setIcomRepeaterData(raw.data(), raw.size(), in_addr{htonl(INADDR_LOOPBACK)}, handler.getPort()));
	EXPECT_EQ(heard.getUser(), "AAAAAAAA");
	EXPECT_EQ(heard.getRepeater(), "AAAAAAAA");
	EXPECT_EQ(heard.getDestination(), target);
	const CHeardData copy(heard);
	EXPECT_EQ(copy.getAddress().s_addr, htonl(INADDR_LOOPBACK));
	EXPECT_EQ(copy.getPort(), handler.getPort());
	handler.close();
}

TEST_F(SocketOpeningIPv6, DCSSendsControlFramesToIPv6Endpoint)
{
	CDCSProtocolHandler handler(port, "", "::1");
	ASSERT_TRUE(handler.open());
	CUDPReaderWriter receiver("::1", 0);
	ASSERT_TRUE(receiver.open());
	const CIPEndpoint peer(CIPAddress("::1"), receiver.getPort());
	const CIPEndpoint source(CIPAddress("::1"), port);
	unsigned char raw[32] = {};
	CIPEndpoint sender;
	ASSERT_TRUE(handler.writePoll(CPollData("F5ZEE  B", "DCS999 A", DIR_OUTGOING, peer)));
	ASSERT_EQ(receiver.read(raw, sizeof(raw), sender), 17);
	EXPECT_EQ(sender, source);
	ASSERT_TRUE(handler.writeConnect(CConnectData("F5ZEE  B", "DCS999 A", CT_ACK, peer)));
	ASSERT_EQ(receiver.read(raw, sizeof(raw), sender), 14);
	EXPECT_EQ(sender, source);
	EXPECT_EQ(std::string(reinterpret_cast<const char*>(raw + 10), 3), "ACK");
	handler.close();
}

TEST_F(SocketOpeningIPv6, DCSKeepsIPv4PollAfterIPv6Packet)
{
	CDCSProtocolHandlerPool pool(port, "127.0.0.1", "::1");
	ASSERT_NE(pool.getIncomingHandler(), nullptr);
	CUDPReaderWriter client("127.0.0.1", "::1", 0);
	ASSERT_TRUE(client.open());
	CPollData outgoing("F5ZEE  B", "DCS999 A", DIR_OUTGOING, in_addr{htonl(INADDR_LOOPBACK)}, port);
	std::array<unsigned char, 22> poll{};
	auto length = outgoing.getDCSData(poll.data(), poll.size());
	ASSERT_EQ(length, 17U);
	ASSERT_TRUE(client.write(poll.data(), length, CIPEndpoint(CIPAddress("::1"), port)));
	EXPECT_EQ(pool.read(), DC_NONE);
	ASSERT_TRUE(client.write(poll.data(), length, CIPEndpoint(CIPAddress("127.0.0.1"), port)));
	ASSERT_EQ(pool.read(), DC_POLL);
	std::unique_ptr<CPollData> packet(pool.readPoll());
	ASSERT_NE(packet, nullptr);
	EXPECT_EQ(packet->getData1(), outgoing.getData1());
	EXPECT_EQ(packet->getData2(), outgoing.getData2());
	EXPECT_EQ(packet->getYourPort(), client.getPort());
	EXPECT_EQ(ntohl(packet->getYourAddress().s_addr), INADDR_LOOPBACK);
}
}
