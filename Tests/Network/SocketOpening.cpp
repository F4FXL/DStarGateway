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
	ASSERT_TRUE(socket.open()) << "The default UDP socket should open.";
	EXPECT_TRUE(socket.isIPv4Open()) << "The legacy constructor should enable IPv4.";
	EXPECT_FALSE(socket.isIPv6Open()) << "The legacy constructor should leave IPv6 disabled.";
	socket.close();
	EXPECT_FALSE(socket.isIPv4Open()) << "Closing the socket should release IPv4.";
	EXPECT_FALSE(socket.isIPv6Open()) << "Closing the socket should leave IPv6 closed.";
}

TEST(SocketOpening, InvalidSettingsNeverEnableFallback)
{
	EXPECT_FALSE(CUDPReaderWriter("127.0.0.1", "invalid", 0).openWithIPv4Fallback())
		<< "Fallback should not mask an invalid IPv6 literal.";
	EXPECT_FALSE(CUDPReaderWriter("", "", 0).openWithIPv4Fallback())
		<< "Fallback should not invent a bind address.";
	EXPECT_FALSE(CUDPReaderWriter("::1", "127.0.0.1", 0).openWithIPv4Fallback())
		<< "Fallback should reject swapped address families.";
	EXPECT_FALSE(CUDPReaderWriter("127.0.0.1", "::1", 65536).openWithIPv4Fallback())
		<< "Fallback should reject a port above 65535.";
}

TEST(SocketOpening, UnavailableIPv6IsOptionalOnlyWhenRequested)
{
	// An unassigned documentation prefix simulates a missing bind address.
	const char* missing = "2001:db8:ffff:ffff::35";
	CUDPReaderWriter socket("127.0.0.1", missing, 0);
	if (socket.open())
		GTEST_SKIP() << "Non-local binding enabled or test address configured";
	EXPECT_FALSE(socket.isIPv4Open()) << "A failed dual bind should roll back IPv4.";
	EXPECT_FALSE(socket.isIPv6Open()) << "The unavailable IPv6 address should remain unbound.";
	ASSERT_TRUE(socket.openWithIPv4Fallback()) << "Explicit fallback should allow the working IPv4 bind.";
	ASSERT_TRUE(socket.isIPv4Open()) << "Fallback should leave IPv4 available.";
	EXPECT_FALSE(socket.isIPv6Open()) << "Fallback should leave the unavailable IPv6 socket closed.";
	unsigned char data = 1;
	ASSERT_TRUE(socket.write(&data, 1, CIPEndpoint(CIPAddress("127.0.0.1"), socket.getPort())))
		<< "IPv4 should still send after fallback.";
	CIPEndpoint sender;
	EXPECT_EQ(socket.read(&data, 1, sender), 1) << "The fallback socket should receive the single test byte.";
	EXPECT_EQ(sender.getPort(), socket.getPort()) << "Fallback should preserve the bound source port.";
	CUDPReaderWriter only6("", missing, 0);
	EXPECT_FALSE(only6.openWithIPv4Fallback())
		<< "IPv6-only mode should fail if the requested address is unavailable.";
	EXPECT_FALSE(only6.isIPv4Open()) << "An IPv6-only bind failure should never activate IPv4.";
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
		ASSERT_GE(fd, 0) << "The OS should create an IPv6 UDP probe socket.";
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
		ASSERT_EQ(result, 0) << "The OS should bind ::1 and report the assigned port.";
		port = ntohs(addr.sin6_port);
		ASSERT_NE(port, 0) << "The probe should obtain a nonzero ephemeral port.";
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
		ASSERT_NE(pool.getIncomingHandler(), nullptr) << "The pool should allocate its incoming handler.";
		EXPECT_EQ(probe6(port), EADDRINUSE) << "The listener should reserve its IPv6 port.";
		auto* outgoing = pool.getHandler();
		ASSERT_NE(outgoing, nullptr) << "The pool should allocate a separate outgoing handler.";
		auto outgoingPort = outgoing->getPort();
		EXPECT_EQ(probe6(outgoingPort), EADDRINUSE) << "The outgoing socket should reserve its own IPv6 port.";
		pool.release(outgoing);
		EXPECT_EQ(probe6(outgoingPort), 0) << "Releasing the outgoing handler should free its IPv6 port.";
		pool.close();
		EXPECT_EQ(probe6(port), 0) << "Closing the pool should free the listening port.";
	}
};

TEST_F(SocketOpeningIPv6, DCS) { checkPool<CDCSProtocolHandlerPool>(); }
TEST_F(SocketOpeningIPv6, DExtra) { checkPool<CDExtraProtocolHandlerPool>(); }
TEST_F(SocketOpeningIPv6, DPlus) { checkPool<CDPlusProtocolHandlerPool>(); }

TEST_F(SocketOpeningIPv6, G2)
{
	CG2ProtocolHandlerPool pool(port, "127.0.0.1", "::1");
	ASSERT_TRUE(pool.open()) << "The G2 pool should bind to IPv6 loopback.";
	EXPECT_EQ(probe6(port), EADDRINUSE) << "G2 should reserve its IPv6 port while open.";
	pool.close();
	EXPECT_EQ(probe6(port), 0) << "Closing G2 should release its IPv6 port.";
}

TEST_F(SocketOpeningIPv6, ConflictRollsBackBothFamilies)
{
	CUDPReaderWriter occupied("::1", 0);
	ASSERT_TRUE(occupied.open()) << "The first socket should reserve the IPv6 port.";
	CUDPReaderWriter socket("127.0.0.1", "::1", occupied.getPort());
	EXPECT_FALSE(socket.openWithIPv4Fallback()) << "An IPv6 port conflict should fail the entire dual bind.";
	EXPECT_FALSE(socket.isIPv4Open()) << "A port conflict should roll back the IPv4 bind.";
	EXPECT_FALSE(socket.isIPv6Open()) << "A port conflict should leave IPv6 closed.";
	occupied.close();
	ASSERT_TRUE(socket.openWithIPv4Fallback())
		<< "Both families should reopen after the conflicting socket closes.";
	EXPECT_TRUE(socket.isIPv4Open()) << "IPv4 should be active after retry.";
	EXPECT_TRUE(socket.isIPv6Open()) << "IPv6 should be active after retry.";
}

TEST_F(SocketOpeningIPv6, G2SendsAMBEToIPv6Endpoint)
{
	CG2ProtocolHandlerPool pool(port, "", "::1");
	ASSERT_TRUE(pool.open()) << "The IPv6 G2 sender should open.";
	CUDPReaderWriter receiver("::1", 0);
	ASSERT_TRUE(receiver.open()) << "The IPv6 G2 receiver should open.";
	CAMBEData frame;
	unsigned char payload[DV_FRAME_LENGTH_BYTES] = {0x42};
	frame.setData(payload, sizeof(payload));
	frame.setDestination(CIPEndpoint(CIPAddress("::1"), receiver.getPort()));
	EXPECT_TRUE(pool.writeAMBE(frame)) << "G2 should send the AMBE frame to the IPv6 endpoint.";

	unsigned char raw[40] = {};
	CIPEndpoint sender;
	EXPECT_EQ(receiver.read(raw, sizeof(raw), sender), 27) << "A G2 AMBE datagram should be 27 bytes.";
	EXPECT_EQ(sender, CIPEndpoint(CIPAddress("::1"), port))
		<< "The G2 sender should use ::1 and the configured port.";
	EXPECT_EQ(raw[15], 0x42) << "The first AMBE payload byte should remain 0x42.";
	pool.close();
}

TEST_F(SocketOpeningIPv6, CCSDualStack)
{
	CCCSProtocolHandler handler(port, "127.0.0.1", "::1");
	ASSERT_TRUE(handler.open()) << "CCS should bind both loopback families.";
	for (const char* address : {"::1", "127.0.0.1"}) {
		CUDPReaderWriter client(address, 0);
		ASSERT_TRUE(client.open()) << "The CCS client should open on " << address;
		const CIPEndpoint source(CIPAddress(address), client.getPort());
		const CIPEndpoint target(CIPAddress(address), port);
		unsigned char raw[100] = {};
		CPollData request("F5ZEE  B", target);
		ASSERT_TRUE(client.write(raw, request.getCCSData(raw, sizeof(raw)), target))
			<< "The client should send a CCS poll over " << address;
		ASSERT_EQ(handler.read(), CT_POLL) << "CCS should classify the datagram as a poll on " << address;
		std::unique_ptr<CPollData> poll(handler.readPoll());
		ASSERT_TRUE(poll) << "The CCS poll should decode on " << address;
		EXPECT_EQ(poll->getDestination(), source) << "The decoded poll should identify the client on " << address;
		EXPECT_EQ(poll->getMyPort(), port) << "The poll should record the CCS listening port.";
		ASSERT_TRUE(handler.writePoll(*poll))
			<< "CCS should return the poll to the originating client on " << address;
		CIPEndpoint sender;
		ASSERT_EQ(client.read(raw, sizeof(raw), sender), 25) << "A CCS poll reply should contain 25 bytes.";
		EXPECT_EQ(sender, target) << "The poll reply should come from the CCS listening endpoint.";

		CHeardData heard;
		heard.setDestination(source);
		ASSERT_TRUE(handler.writeHeard(heard)) << "CCS should send the heard frame on " << address;
		ASSERT_EQ(client.read(raw, sizeof(raw), sender), 100) << "A CCS heard frame should contain 100 bytes.";
		EXPECT_EQ(sender, target) << "The heard frame should originate from the CCS listener.";
		ASSERT_TRUE(client.write(raw, 100U, target))
			<< "The client should echo the complete heard frame on " << address;
		ASSERT_EQ(handler.read(), CT_DATA) << "CCS should classify the echoed frame as data.";
		std::unique_ptr<CAMBEData> audio(handler.readData());
		ASSERT_TRUE(audio) << "The echoed CCS frame should decode as AMBE.";
		EXPECT_EQ(audio->getDestination(), source) << "The CCS frame should retain the client endpoint.";
		EXPECT_EQ(audio->getHeader().getDestination(), source)
			<< "The embedded header should retain the same client endpoint.";
	}
	handler.close();
}

TEST(SocketOpening, CCSIPv4AndIcomHeard)
{
	CCCSProtocolHandler handler(0, "127.0.0.1");
	ASSERT_TRUE(handler.open()) << "The legacy CCS handler should bind to IPv4 loopback.";
	ASSERT_NE(handler.getPort(), 0U) << "CCS should report the port assigned by the OS.";
	CUDPReaderWriter client("127.0.0.1", 0);
	ASSERT_TRUE(client.open()) << "The IPv4 test client should open.";
	const CIPEndpoint target(CIPAddress("127.0.0.1"), handler.getPort());
	const unsigned char message[20] = "DTMF_CALL:F5ZEE  B";
	ASSERT_TRUE(client.write(message, sizeof(message), target))
		<< "The client should send the DTMF response to CCS.";
	ASSERT_EQ(handler.read(), CT_MISC) << "CCS should classify the DTMF response as a miscellaneous message.";
	std::unique_ptr<CCCSData> data(handler.readMisc());
	ASSERT_TRUE(data) << "The DTMF response should decode successfully.";
	EXPECT_EQ(data->getMyPort(), handler.getPort()) << "The message should record the local CCS port.";
	EXPECT_EQ(data->getDestination(), CIPEndpoint(CIPAddress("127.0.0.1"), client.getPort()))
		<< "The decoded message should identify the IPv4 client.";

	CHeardData heard;
	std::array<unsigned char, 26> raw;
	raw.fill('A');
	ASSERT_TRUE(heard.setIcomRepeaterData(raw.data(), raw.size(), in_addr{htonl(INADDR_LOOPBACK)}, handler.getPort()))
		<< "The Icom decoder should accept fixed-width callsigns without terminators.";
	EXPECT_EQ(heard.getUser(), "AAAAAAAA") << "The user field should contain exactly AAAAAAAA.";
	EXPECT_EQ(heard.getRepeater(), "AAAAAAAA") << "The repeater field should contain exactly AAAAAAAA.";
	EXPECT_EQ(heard.getDestination(), target) << "The Icom frame should retain the supplied IPv4 endpoint.";
	const CHeardData copy(heard);
	EXPECT_EQ(copy.getAddress().s_addr, htonl(INADDR_LOOPBACK))
		<< "Copying the heard frame should preserve IPv4 loopback.";
	EXPECT_EQ(copy.getPort(), handler.getPort()) << "Copying the heard frame should preserve the UDP port.";
	handler.close();
}

TEST_F(SocketOpeningIPv6, DCSSendsControlFramesToIPv6Endpoint)
{
	CDCSProtocolHandler handler(port, "", "::1");
	ASSERT_TRUE(handler.open()) << "The DCS sender should bind to ::1.";
	CUDPReaderWriter receiver("::1", 0);
	ASSERT_TRUE(receiver.open()) << "The DCS receiver should bind to ::1.";
	const CIPEndpoint peer(CIPAddress("::1"), receiver.getPort());
	const CIPEndpoint source(CIPAddress("::1"), port);
	unsigned char raw[32] = {};
	CIPEndpoint sender;
	ASSERT_TRUE(handler.writePoll(CPollData("F5ZEE  B", "DCS999 A", DIR_OUTGOING, peer)))
		<< "DCS should send a poll to the IPv6 peer.";
	ASSERT_EQ(receiver.read(raw, sizeof(raw), sender), 17) << "An outgoing DCS poll should contain 17 bytes.";
	EXPECT_EQ(sender, source) << "The poll should come from the configured DCS port on ::1.";
	ASSERT_TRUE(handler.writeConnect(CConnectData("F5ZEE  B", "DCS999 A", CT_ACK, peer)))
		<< "DCS should send an ACK to the IPv6 peer.";
	ASSERT_EQ(receiver.read(raw, sizeof(raw), sender), 14) << "A DCS ACK should contain 14 bytes.";
	EXPECT_EQ(sender, source) << "The ACK should use the same source endpoint as the poll.";
	EXPECT_EQ(std::string(reinterpret_cast<const char*>(raw + 10), 3), "ACK")
		<< "Bytes 10 through 12 should contain ACK.";
	handler.close();
}

TEST_F(SocketOpeningIPv6, DCSReceivesIPv6AndIPv4Polls)
{
	CDCSProtocolHandlerPool pool(port, "127.0.0.1", "::1");
	ASSERT_NE(pool.getIncomingHandler(), nullptr) << "The DCS pool should open a dual-stack listener.";
	CUDPReaderWriter client("127.0.0.1", "::1", 0);
	ASSERT_TRUE(client.open()) << "The DCS client should bind both loopback families.";
	CPollData outgoing("F5ZEE  B", "DCS999 A", DIR_OUTGOING, in_addr{htonl(INADDR_LOOPBACK)}, port);
	std::array<unsigned char, 22> poll{};
	auto length = outgoing.getDCSData(poll.data(), poll.size());
	ASSERT_EQ(length, 17U) << "The encoded DCS poll should contain 17 bytes.";
	for (const char* host : {"::1", "127.0.0.1"}) {
		const CIPAddress ip(host);
		ASSERT_TRUE(client.write(poll.data(), length, CIPEndpoint(ip, port)))
			<< "The DCS client should send a poll to " << host;
		ASSERT_EQ(pool.read(), DC_POLL) << "The listener should recognize a poll on " << host;
		std::unique_ptr<CPollData> packet(pool.readPoll());
		ASSERT_NE(packet, nullptr) << "The poll should decode on " << host;
		EXPECT_EQ(packet->getData1(), outgoing.getData1()) << "The poll should preserve the repeater callsign.";
		EXPECT_EQ(packet->getData2(), outgoing.getData2()) << "The poll should preserve the reflector callsign.";
		EXPECT_EQ(packet->getDestination(), CIPEndpoint(ip, client.getPort()))
			<< "The sender should match the client port and address " << host;
		EXPECT_EQ(packet->getMyPort(), port) << "Both families should report the same local DCS port.";
	}
}
}
