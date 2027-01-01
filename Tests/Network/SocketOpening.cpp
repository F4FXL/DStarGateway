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
#include "NetUtils.h"
#include <gtest/gtest.h>
#include <array>
#include <memory>
#include <cerrno>
#include <netinet/in.h>
#if defined(__linux__) && !defined(IPV6_PREFER_SRC_PUBLIC) && __has_include(<linux/in6.h>)
#include <linux/in6.h>
#endif
#include <sys/socket.h>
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

#if defined(IPV6_ADDR_PREFERENCES) && defined(IPV6_PREFER_SRC_PUBLIC)
TEST_F(SocketOpeningIPv6, PreferPublicSourceOnlyForWildcardIPv6)
{
	for (int type : {SOCK_STREAM, SOCK_DGRAM}) {
		SCOPED_TRACE(type);
		const int fd = ::socket(AF_INET6, type, 0);
		ASSERT_GE(fd, 0);
		int initial = 0, actual = 0;
		socklen_t size = sizeof(initial);
		if (::getsockopt(fd, IPPROTO_IPV6, IPV6_ADDR_PREFERENCES, &initial, &size) != 0) {
			::close(fd);
			GTEST_SKIP() << "The kernel does not expose IPv6 source preferences.";
		}

		for (const char* local : {"0.0.0.0", "::1", "2001:db8::1"}) {
			CNetUtils::preferPublicIPv6(fd, CIPAddress(local));
			EXPECT_EQ(::getsockopt(fd, IPPROTO_IPV6, IPV6_ADDR_PREFERENCES, &actual, &size), 0);
			EXPECT_EQ(actual, initial) << "Leave the socket policy unchanged for " << local;
		}

		CNetUtils::preferPublicIPv6(fd, CIPAddress("::"));
		EXPECT_EQ(::getsockopt(fd, IPPROTO_IPV6, IPV6_ADDR_PREFERENCES, &actual, &size), 0);
		EXPECT_NE(actual & IPV6_PREFER_SRC_PUBLIC, 0) << "Prefer a non-temporary source for wildcard binds.";
		::close(fd);
	}
}
#endif

TEST_F(SocketOpeningIPv6, IndependentPortsPreserveSourceAndDestination)
{
	using Family = CIPAddress::Family;
	CUDPReaderWriter reserve("127.0.0.1", 0U);
	ASSERT_TRUE(reserve.open()) << "Reserve an IPv4 port for the dual listener.";
	const auto port4 = reserve.getPort();
	reserve.close();
	if (port4 == port)
		GTEST_SKIP() << "The two independent ports must differ for this test.";
	CUDPReaderWriter listener("127.0.0.1", "::1", port4, port);
	ASSERT_TRUE(listener.open()) << "Open the two distinct loopback ports.";
	EXPECT_EQ(listener.getPort(), port4) << "The legacy getter should report the primary port.";
	EXPECT_EQ(listener.getPort(Family::Invalid), 0U) << "An invalid family has no binding.";
	for (const auto& target : {CIPEndpoint(CIPAddress("127.0.0.1"), port4), CIPEndpoint(CIPAddress("::1"), port)}) {
		EXPECT_EQ(listener.getPort(target.getAddress().getFamily()), target.getPort()) << "Report the actual family port.";
		CUDPReaderWriter peer(target.getAddress().toString(), 0U);
		ASSERT_TRUE(peer.open()) << "Open an independent peer.";
		unsigned char byte = 35U;
		CIPEndpoint sender;
		ASSERT_TRUE(peer.write(&byte, 1U, target)) << "Send to the family-specific listener.";
		ASSERT_EQ(listener.read(&byte, 1U, sender), 1) << "Receive the datagram on the selected port.";
		ASSERT_TRUE(listener.write(&byte, 1U, sender)) << "Reply from the original listener.";
		ASSERT_EQ(peer.read(&byte, 1U, sender), 1) << "Receive the reply.";
		EXPECT_EQ(sender, target) << "The source endpoint must match the original target.";
	}
	listener.close();
	EXPECT_EQ(listener.getPort(Family::IPv4), 0U) << "Closing must clear the IPv4 binding.";
	EXPECT_EQ(listener.getPort(Family::IPv6), 0U) << "Closing must clear the IPv6 binding.";
	ASSERT_TRUE(listener.open()) << "The same two requested ports should reopen.";
	EXPECT_EQ(listener.getPort(Family::IPv6), port) << "Reopening should preserve the IPv6 request.";
}

TEST_F(SocketOpeningIPv6, SharedAndIndependentEphemeralBindings)
{
	using Family = CIPAddress::Family;
	CUDPReaderWriter shared("127.0.0.1", "::1", 0U);
	ASSERT_TRUE(shared.open()) << "Legacy dual binding should allocate a shared ephemeral port.";
	EXPECT_NE(shared.getPort(), 0U) << "The shared port should be assigned.";
	EXPECT_EQ(shared.getPort(Family::IPv4), shared.getPort(Family::IPv6)) << "Legacy callers require the same port.";
	shared.close();
	CUDPReaderWriter only6("", "::1", 0U, port);
	ASSERT_TRUE(only6.open()) << "IPv6 alone should bind the fourth argument.";
	EXPECT_EQ(only6.getPort(), port) << "IPv6 should be primary when IPv4 is disabled.";
	EXPECT_EQ(only6.getPort(Family::IPv4), 0U) << "A disabled family has no port.";
	only6.close();
	CUDPReaderWriter split("127.0.0.1", "::1", 0U, port);
	ASSERT_TRUE(split.open()) << "An ephemeral IPv4 port may accompany a fixed IPv6 port.";
	EXPECT_NE(split.getPort(Family::IPv4), 0U) << "IPv4 should receive a dynamic port.";
	EXPECT_EQ(split.getPort(Family::IPv6), port) << "IPv6 should retain the requested fixed port.";
}

TEST_F(SocketOpeningIPv6, SplitPortsRespectFallbackAndRollback)
{
	using Family = CIPAddress::Family;
	CUDPReaderWriter occupied("::1", 0U);
	ASSERT_TRUE(occupied.open()) << "Reserve an exclusive IPv6 port.";
	CUDPReaderWriter split("127.0.0.1", "::1", 0U, occupied.getPort());
	EXPECT_FALSE(split.openWithIPv4Fallback()) << "A conflict on the separate IPv6 port must remain fatal.";
	EXPECT_EQ(split.getIPFamilies(), IPS_NONE) << "A conflict must release the primary binding.";
	EXPECT_EQ(split.getPort(Family::IPv4), 0U) << "Rollback must clear the actual IPv4 port.";
	EXPECT_FALSE(CUDPReaderWriter("127.0.0.1", "::1", 0U, 65536U).openWithIPv4Fallback())
		<< "Reject an invalid second port before converting to 16 bits.";
	CUDPReaderWriter fallback("127.0.0.1", "2001:db8:ffff:ffff::35", 0U, port);
	if (fallback.open())
		GTEST_SKIP() << "Non-local binding enabled or test address configured";
	ASSERT_TRUE(fallback.openWithIPv4Fallback()) << "An unavailable IPv6 address should allow IPv4 fallback.";
	EXPECT_NE(fallback.getPort(Family::IPv4), 0U) << "Fallback should keep the actual IPv4 port.";
	EXPECT_EQ(fallback.getPort(Family::IPv6), 0U) << "An unavailable IPv6 listener must report no bound port.";
}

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

TEST_F(SocketOpeningIPv6, G2ReceivesBothFamiliesWithTheSameStreamId)
{
	CG2ProtocolHandlerPool pool(port, "127.0.0.1", "::1");
	ASSERT_TRUE(pool.open()) << "G2 should bind both loopback addresses on one port.";
	CUDPReaderWriter v4("127.0.0.1", 0), v6("::1", 0);
	ASSERT_TRUE(v4.open()) << "The IPv4 peer should get an ephemeral port.";
	ASSERT_TRUE(v6.open()) << "The IPv6 peer should get an ephemeral port.";
	const CIPEndpoint source4(CIPAddress("127.0.0.1"), v4.getPort());
	const CIPEndpoint source6(CIPAddress("::1"), v6.getPort());
	unsigned char raw[60] = {};
	CHeaderData header;
	header.setId(123U);
	const unsigned int length = header.getG2Data(raw, sizeof(raw), true);
	for (const auto& peer : {source6, source4}) {
		auto& sender = peer == source6 ? v6 : v4;
		const CIPEndpoint target(peer.getAddress(), port);
		ASSERT_TRUE(sender.write(raw, 15U, target)) << "The truncated header should reach the G2 socket.";
		ASSERT_TRUE(sender.write(raw, length, target)) << "The complete G2 header should reach the same socket.";
		ASSERT_EQ(pool.read(), GT_HEADER) << "G2 should skip the truncated header and decode the complete one.";
		std::unique_ptr<CHeaderData> received(pool.readHeader());
		ASSERT_NE(received, nullptr) << "A complete DSVT header should decode.";
		EXPECT_EQ(received->getDestination(), peer) << "The header should retain the source address and port.";
		EXPECT_EQ(received->getId(), 123U) << "Both families should preserve stream ID 123.";
	}

	CAMBEData frame;
	frame.setId(123U);
	frame.setSeq(1U);
	const unsigned int size = frame.getG2Data(raw, sizeof(raw));
	for (const auto& peer : {source4, source6}) {
		auto& sender = peer == source6 ? v6 : v4;
		ASSERT_TRUE(sender.write(raw, size, CIPEndpoint(peer.getAddress(), port)))
			<< "Each peer should be able to send a voice frame.";
		ASSERT_EQ(pool.read(), GT_AMBE) << "Both address families should deliver AMBE frames.";
		std::unique_ptr<CAMBEData> received(pool.readAMBE());
		ASSERT_NE(received, nullptr) << "The voice frame should decode.";
		EXPECT_EQ(received->getDestination(), peer) << "The two senders should remain distinct despite identical IDs.";
		EXPECT_EQ(received->getId(), 123U) << "Voice data should retain the header stream ID.";
	}
}

TEST_F(SocketOpeningIPv6, G2UsesFamilyPortsInBothDirections)
{
	CUDPReaderWriter check4("127.0.0.1", 40000U);
	if (!check4.open() || probe6(9011U) == EADDRINUSE)
		GTEST_SKIP() << "The loopback G2 ports are already in use.";
	check4.close();
	CG2ProtocolHandlerPool pool(G2_DV_PORT_IPV4, G2_DV_PORT_IPV6, "127.0.0.1", "::1");
	ASSERT_TRUE(pool.open()) << "Both G2 listeners must open together.";
	for (const auto& target : {CIPEndpoint(CIPAddress("127.0.0.1"), 40000U), CIPEndpoint(CIPAddress("::1"), 9011U)}) {
		CUDPReaderWriter peer(target.getAddress().toString(), 0U);
		ASSERT_TRUE(peer.open()) << "Bind a peer on the selected family.";
		const CIPEndpoint source(target.getAddress(), peer.getPort());
		CHeaderData header;
		header.setId(123U);
		unsigned char raw[60]{};
		const auto length = header.getG2Data(raw, sizeof(raw), true);
		ASSERT_TRUE(peer.write(raw, length, target)) << "Send a header to the standard G2 port.";
		ASSERT_EQ(pool.read(), GT_HEADER) << "The pool must receive on the port for this family.";
		std::unique_ptr<CHeaderData> received(pool.readHeader());
		ASSERT_NE(received, nullptr) << "Decode the incoming header.";
		EXPECT_EQ(received->getDestination(), source) << "Remember the actual source endpoint.";
		ASSERT_TRUE(pool.writeHeader(*received)) << "Return the header to the explicit source port.";
		CIPEndpoint origin;
		for (unsigned int i = 0; i < 5U; ++i) {
			ASSERT_EQ(peer.read(raw, sizeof(raw), origin), 56) << "Receive all five header copies.";
			EXPECT_EQ(origin, target) << "Each header should originate from the family-specific listener.";
		}
		CAMBEData voice;
		voice.setId(123U);
		voice.setDestination(source);
		ASSERT_TRUE(pool.writeAMBE(voice)) << "Send voice to the peer on the same socket.";
		ASSERT_EQ(peer.read(raw, sizeof(raw), origin), 27) << "Receive one voice datagram.";
		EXPECT_EQ(origin, target) << "Voice and headers must share the same source port.";
	}
}

TEST_F(SocketOpeningIPv6, G2LearnsIPv6NatPortAndHonorsExplicitPorts)
{
	CG2ProtocolHandlerPool pool(port, "", "::1");
	ASSERT_TRUE(pool.open()) << "G2 should bind an IPv6-only socket.";
	CUDPReaderWriter first("::1", 0), second("::1", 0);
	ASSERT_TRUE(first.open()) << "The first IPv6 peer should bind.";
	ASSERT_TRUE(second.open()) << "The second IPv6 peer should use a different port.";
	if (first.getPort() == G2_DV_PORT_IPV6 || second.getPort() == G2_DV_PORT_IPV6)
		GTEST_SKIP() << "The NAT test needs two non-standard source ports.";
	const CIPAddress loopback("::1");
	const CIPEndpoint target(loopback, port);
	unsigned char raw[60] = {};
	ASSERT_TRUE(first.write(raw, 1U, target)) << "The first peer should send a one-byte NAT probe.";
	EXPECT_EQ(pool.read(), GT_NONE) << "A NAT probe should not be decoded as a voice frame.";

	CAMBEData frame;
	frame.setDestination(CIPEndpoint(loopback, G2_DV_PORT_IPV6));
	ASSERT_TRUE(pool.writeAMBE(frame)) << "G2 should reuse the port learned from the NAT probe.";
	CIPEndpoint sender;
	ASSERT_EQ(first.read(raw, sizeof(raw), sender), 27) << "The mapped port should receive the G2 voice frame.";
	EXPECT_EQ(sender, target) << "The reply should originate from the listening port.";
	frame.setDestination(CIPEndpoint(loopback, second.getPort()));
	ASSERT_TRUE(pool.writeAMBE(frame)) << "An explicit second port should take precedence over the learned port.";
	ASSERT_EQ(second.read(raw, sizeof(raw), sender), 27) << "The second peer should receive its own frame.";
	EXPECT_FALSE(pool.supports(CIPAddress("127.0.0.1"))) << "An IPv6-only G2 pool should reject IPv4 routes.";
	EXPECT_FALSE(pool.supports(CIPAddress("::"))) << "The wildcard bind address should not be a G2 destination.";
	frame.setDestination(CIPEndpoint(loopback, 0U));
	EXPECT_FALSE(pool.writeAMBE(frame)) << "G2 should reject a destination with port zero.";
}

TEST_F(SocketOpeningIPv6, G2SendsIPv6NatProbe)
{
	if (port == G2_DV_PORT_IPV6)
		GTEST_SKIP() << "The probe sender and receiver need different ports.";
	CUDPReaderWriter receiver("::1", G2_DV_PORT_IPV6);
	if (!receiver.open())
		GTEST_SKIP() << "The local G2 port is unavailable for the NAT probe test.";
	CG2ProtocolHandlerPool pool(port, "", "::1");
	ASSERT_TRUE(pool.open()) << "The IPv6 sender should open its G2 socket.";
	EXPECT_FALSE(pool.traverseNat("127.0.0.1", true)) << "An IPv6-only socket should reject an IPv4 probe.";
	ASSERT_TRUE(pool.traverseNat("::1", false)) << "The probe should be sent to the G2 port on ::1.";
	unsigned char raw[2] = {0xff, 0xff};
	CIPEndpoint sender;
	ASSERT_EQ(receiver.read(raw, sizeof(raw), sender), 1) << "The probe should contain exactly one byte.";
	EXPECT_EQ(raw[0], 0U) << "The G2 NAT probe byte should be zero.";
	EXPECT_EQ(sender, CIPEndpoint(CIPAddress("::1"), port)) << "The probe should originate from the listening socket.";
	ASSERT_TRUE(pool.traverseNat("localhost", true)) << "An IRC hostname should resolve through the IPv6 socket.";
	EXPECT_EQ(receiver.read(raw, sizeof(raw), sender), 1) << "The hostname should deliver the same one-byte probe.";
}

TEST_F(SocketOpeningIPv6, G2SendsIPv6Headers)
{
	CG2ProtocolHandlerPool pool(port, "", "::1");
	ASSERT_TRUE(pool.open()) << "The G2 sender should bind to IPv6 loopback.";
	CUDPReaderWriter receiver("::1", 0);
	ASSERT_TRUE(receiver.open()) << "The IPv6 receiver should bind to an ephemeral port.";
	CHeaderData header;
	header.setId(123U);
	header.setDestination(CIPEndpoint(CIPAddress("::1"), receiver.getPort()));
	ASSERT_TRUE(pool.writeHeader(header)) << "The G2 header should be sent to the IPv6 peer.";
	unsigned char raw[60] = {};
	CIPEndpoint sender;
	for (unsigned int i = 0U; i < 5U; ++i) {
		ASSERT_EQ(receiver.read(raw, sizeof(raw), sender), 56) << "Each of the five G2 headers should contain 56 bytes.";
		EXPECT_EQ(sender, CIPEndpoint(CIPAddress("::1"), port)) << "All headers should come from the same G2 port.";
		EXPECT_EQ(std::string(reinterpret_cast<const char*>(raw), 4U), "DSVT") << "The G2 signature should be DSVT.";
	}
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
	ASSERT_TRUE(heard.setIcomRepeaterData(raw.data(), raw.size(), target))
		<< "The Icom decoder should accept fixed-width callsigns without terminators.";
	EXPECT_EQ(heard.getUser(), "AAAAAAAA") << "The user field should contain exactly AAAAAAAA.";
	EXPECT_EQ(heard.getRepeater(), "AAAAAAAA") << "The repeater field should contain exactly AAAAAAAA.";
	EXPECT_EQ(heard.getDestination(), target) << "The Icom frame should retain the supplied IPv4 endpoint.";
	const CHeardData copy(heard);
	EXPECT_EQ(copy.getDestination(), target)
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
	CPollData outgoing("F5ZEE  B", "DCS999 A", DIR_OUTGOING, CIPEndpoint(CIPAddress("127.0.0.1"), port));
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
