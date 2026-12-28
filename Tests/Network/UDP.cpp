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

#include <gtest/gtest.h>
#include "UDPReaderWriter.h"
#include <chrono>
#include <array>
#include <cerrno>
#include <netinet/in.h>
#include <sys/socket.h>
#include <unistd.h>
#include <thread>

namespace {
const CIPAddress v4("127.0.0.1");
const CIPAddress v6("::1");

template<class Read> int waitPacket(Read read)
{
	for (int i = 0; i < 500; ++i) {
		int result = read();
		if (result != 0)
			return result;
		std::this_thread::sleep_for(std::chrono::milliseconds(1));
	}
	return 0;
}

TEST(Network, Addresses)
{
	EXPECT_TRUE(v4.isIPv4()) << "127.0.0.1 should parse as IPv4.";
	EXPECT_TRUE(v6.isIPv6()) << "::1 should parse as IPv6.";
	EXPECT_TRUE(v4.isLoopback()) << "127.0.0.1 should identify IPv4 loopback.";
	EXPECT_TRUE(v6.isLoopback()) << "::1 should identify IPv6 loopback.";
	EXPECT_FALSE(CIPAddress("bad").isValid()) << "The parser should reject a nonnumeric address.";
	EXPECT_NE(CIPAddress("fe80::1%1"), CIPAddress("fe80::1%2"))
		<< "Interface scope should distinguish identical link-local addresses.";
	EXPECT_EQ(CIPAddress("0:0:0:0:0:0:0:1"), v6) << "Expanded and compressed IPv6 loopback should compare equal.";
	EXPECT_EQ(CIPEndpoint(v4, 30051).toString(), "127.0.0.1:30051")
		<< "IPv4 endpoints should use address:port notation.";
	EXPECT_EQ(CIPEndpoint(v6, 30051).toString(), "[::1]:30051")
		<< "IPv6 endpoints should enclose the address in brackets.";
	EXPECT_NE(CIPEndpoint(v6, 1), CIPEndpoint(v6, 2)) << "The port should contribute to endpoint equality.";
	EXPECT_EQ(CIPAddress::resolve("::1"), std::vector<CIPAddress>{v6})
		<< "Resolving ::1 should return only IPv6 loopback.";
	EXPECT_TRUE(CIPAddress::resolve("").empty()) << "An empty host should return no candidates.";
	EXPECT_FALSE(CIPAddress::resolve("localhost").empty()) << "localhost should resolve locally.";
}

TEST(Network, IPv4Loopback)
{
	CUDPReaderWriter socket("127.0.0.1", 0);
	ASSERT_TRUE(socket.open()) << "The socket should bind to IPv4 loopback.";
	EXPECT_EQ(socket.getIPFamilies(), IPS_IPV4) << "The socket should report only IPv4.";
	const CIPEndpoint target(v4, socket.getPort());
	CIPEndpoint sender;
	unsigned char byte = 17;
	ASSERT_TRUE(socket.write(&byte, 1, target)) << "The socket should send one byte to its own port.";
	byte = 0;
	ASSERT_EQ(waitPacket([&]{ return socket.read(&byte, 1, sender); }), 1)
		<< "The socket should receive one byte.";
	EXPECT_EQ(sender, target) << "The datagram should originate from the bound endpoint.";
	EXPECT_EQ(byte, 17) << "The payload should survive the round trip.";
}

TEST(Network, UDPRouteSelectionRequiresOpenFamily)
{
	CUDPReaderWriter socket("127.0.0.1", 0U);
	const std::vector<CIPAddress> candidates{v6, v4};
	EXPECT_FALSE(socket.hasRoute(v4)) << "A configured but closed socket must not advertise a route.";
	ASSERT_TRUE(socket.open()) << "The IPv4 socket should bind to loopback.";
	EXPECT_TRUE(socket.hasRoute(v4)) << "The IPv4 socket should reach loopback.";
	EXPECT_FALSE(socket.hasRoute(v6)) << "An IPv4 socket cannot reach IPv6 loopback.";
	EXPECT_EQ(socket.selectAddress(candidates, IPS_DUAL_PREFER_IPV6), v4) << "IPv6 preference cannot enable a closed socket.";
	EXPECT_FALSE(socket.selectAddress(candidates, IPS_IPV6).isValid()) << "An IPv6-only request must not fall back to IPv4.";
	socket.close();
	EXPECT_FALSE(socket.selectAddress(candidates, IPS_DUAL).isValid()) << "Closing the socket must disable both families.";
}

TEST(Network, DualStack)
{
	// Check OS support independently so a regression in open() fails this test.
	int fd = ::socket(AF_INET6, SOCK_DGRAM, 0);
	if (fd < 0 && (errno == EAFNOSUPPORT || errno == EPROTONOSUPPORT))
		GTEST_SKIP() << "IPv6 unavailable";
	ASSERT_GE(fd, 0) << "The OS should create an IPv6 UDP probe socket.";
	sockaddr_in6 local{};
	local.sin6_family = AF_INET6;
	local.sin6_addr = in6addr_loopback;
	int status = ::bind(fd, reinterpret_cast<sockaddr*>(&local), sizeof(local));
	int bindError = errno;
	::close(fd);
	if (status < 0 && bindError == EADDRNOTAVAIL)
		GTEST_SKIP() << "IPv6 loopback unavailable";
	ASSERT_EQ(status, 0) << "The OS should bind the probe to ::1.";
	CUDPReaderWriter client("::1", 0);
	ASSERT_TRUE(client.open()) << "The client should bind to IPv6 loopback.";
	EXPECT_EQ(client.getIPFamilies(), IPS_IPV6) << "The IPv6 client should report only IPv6.";
	CUDPReaderWriter server("127.0.0.1", "::1", 0);
	ASSERT_TRUE(server.open()) << "The server should open both families on one port.";
	EXPECT_EQ(server.getIPFamilies(), IPS_DUAL) << "Both open sockets should be reported without preference.";
	EXPECT_TRUE(client.hasRoute(v6)) << "An IPv6-only socket stores its source in the primary slot.";
	EXPECT_TRUE(server.hasRoute(v6)) << "A dual-stack socket stores its IPv6 source in the secondary slot.";
	EXPECT_EQ(client.selectAddress({v4, v6}, IPS_DUAL), v6) << "The IPv6-only client must ignore IPv4.";
	EXPECT_EQ(server.selectAddress({v4, v6}, IPS_DUAL_PREFER_IPV6), v6) << "Prefer IPv6 when its route exists.";
	EXPECT_EQ(server.selectAddress({CIPAddress("fe80::1"), v4}, IPS_DUAL_PREFER_IPV6), v4) << "An unscoped link-local peer must not hide IPv4.";
	auto port = server.getPort();
	ASSERT_NE(port, 0U) << "The OS should assign a nonzero port.";
	unsigned char byte = 8;
	ASSERT_TRUE(client.write(&byte, 1, CIPEndpoint(v6, port)))
		<< "The IPv6 client should send a byte to the server.";
	ASSERT_TRUE(server.write(&byte, 1, CIPEndpoint(v4, port)))
		<< "The server should enqueue the first IPv4 datagram.";
	ASSERT_TRUE(server.write(&byte, 1, CIPEndpoint(v4, port)))
		<< "The server should enqueue a second IPv4 datagram.";
	CIPEndpoint sender;
	ASSERT_EQ(waitPacket([&]{ return server.read(&byte, 1, sender); }), 1)
		<< "The server should receive the first queued byte.";
	EXPECT_EQ(sender, CIPEndpoint(v4, port)) << "The first read should select the IPv4 datagram.";
	ASSERT_EQ(waitPacket([&]{ return server.read(&byte, 1, sender); }), 1)
		<< "The next read should deliver the waiting IPv6 byte.";
	ASSERT_EQ(sender, CIPEndpoint(v6, client.getPort()))
		<< "The waiting IPv6 client should be served before the second IPv4 datagram.";
	ASSERT_TRUE(server.write(&byte, 1, sender)) << "The server should reply to the IPv6 sender.";
	ASSERT_EQ(waitPacket([&]{ return client.read(&byte, 1, sender); }), 1)
		<< "The IPv6 client should receive a one-byte reply.";
	EXPECT_EQ(sender, CIPEndpoint(v6, port)) << "The reply should originate from the shared IPv6 port.";
	EXPECT_EQ(byte, 8) << "The echoed byte should still contain 8.";
}

TEST(Network, FailedOpenAndReopen)
{
	EXPECT_FALSE(CUDPReaderWriter("invalid", 0).open())
		<< "An invalid bind address should prevent opening the socket.";
	EXPECT_FALSE(CUDPReaderWriter("", 65536).open())
		<< "Port 65536 should be rejected before conversion to 16 bits.";
	CUDPReaderWriter invalid("127.0.0.1", "127.0.0.1", 0);
	EXPECT_FALSE(invalid.open()) << "An IPv4 address cannot serve as the IPv6 bind address.";
	EXPECT_EQ(invalid.getPort(), 0U) << "An invalid dual-stack bind should leave the port unassigned.";
	EXPECT_EQ(invalid.getIPFamilies(), IPS_NONE) << "Failed binding should leave no family enabled.";
	CUDPReaderWriter blocker("127.0.0.1", 0);
	ASSERT_TRUE(blocker.open()) << "The first socket should reserve a port.";
	CUDPReaderWriter socket("127.0.0.1", blocker.getPort());
	ASSERT_FALSE(socket.open()) << "The reserved port should prevent a second bind.";
	blocker.close();
	ASSERT_TRUE(socket.open()) << "The socket should reopen after a failed bind.";
	unsigned char byte = 1;
	EXPECT_FALSE(socket.write(&byte, 1, CIPEndpoint())) << "Sending to an unset endpoint should fail.";
	socket.close();
	socket.close();
	EXPECT_TRUE(socket.open()) << "Closing twice should leave the socket reusable.";
}

TEST(Network, IdleReadPreservesSenderAndBuffer)
{
	CUDPReaderWriter socket("127.0.0.1", 0);
	ASSERT_TRUE(socket.open()) << "The idle-read test should bind to IPv4 loopback.";
	const CIPEndpoint original(v4, 30051U);
	CIPEndpoint sender = original;
	unsigned char byte = 0xA5;
	EXPECT_EQ(socket.read(&byte, 1, sender), 0) << "An open socket with no data should return zero.";
	EXPECT_EQ(sender, original) << "An idle read should preserve the sender endpoint.";
	EXPECT_EQ(byte, 0xA5) << "An idle read should leave the buffer untouched.";
	socket.close();
	EXPECT_EQ(socket.read(&byte, 1, sender), -1) << "Reading a closed socket should return -1.";
	EXPECT_EQ(sender, original) << "A failed read should preserve the sender endpoint.";
}

TEST(Network, BinaryRoundTrip)
{
	CUDPReaderWriter client("127.0.0.1", 0);
	CUDPReaderWriter server("127.0.0.1", 0);
	ASSERT_TRUE(client.open()) << "The client should bind to loopback.";
	ASSERT_TRUE(server.open()) << "The endpoint server should bind to loopback.";
	ASSERT_NE(client.getPort(), server.getPort()) << "Client and server should receive different ephemeral ports.";
	const CIPEndpoint target(v4, server.getPort());
	const std::array<unsigned char, 8> payload{{0x44, 0x53, 0x56, 0x54, 0x00, 0xFF, 0x80, 0x01}};
	ASSERT_TRUE(client.write(payload.data(), payload.size(), target))
		<< "The client should send the binary payload.";

	CIPEndpoint sender;
	std::array<unsigned char, 8> buffer{};
	ASSERT_EQ(waitPacket([&]{ return server.read(buffer.data(), buffer.size(), sender); }), 8)
		<< "The endpoint reader should receive all eight bytes.";
	EXPECT_EQ(buffer, payload) << "Embedded zero and high-bit bytes should survive the UDP send.";
	ASSERT_EQ(sender, CIPEndpoint(v4, client.getPort()))
		<< "The endpoint should identify the IPv4 client and its port.";
	ASSERT_TRUE(server.write(buffer.data(), buffer.size(), sender))
		<< "The endpoint writer should echo the packet to the client.";

	buffer.fill(0);
	ASSERT_EQ(waitPacket([&]{ return client.read(buffer.data(), buffer.size(), sender); }), 8)
		<< "The client should receive all eight bytes.";
	EXPECT_EQ(buffer, payload) << "The echoed payload should match the original byte for byte.";
	EXPECT_EQ(sender, target) << "The reply should identify the server address and port.";
}

TEST(Network, WriteRejectsUnavailableFamily)
{
	CUDPReaderWriter socket("127.0.0.1", 0);
	ASSERT_TRUE(socket.open()) << "The socket should bind to IPv4 loopback.";
	const unsigned char byte = 1;
	EXPECT_FALSE(socket.write(&byte, 1, CIPEndpoint(v6, socket.getPort())))
		<< "An IPv4 socket cannot send to an IPv6 destination.";
	EXPECT_EQ(socket.getIPFamilies(), IPS_IPV4) << "A rejected write should leave the IPv4 socket open.";
}

TEST(Network, DestructorReleasesPort)
{
	unsigned int port = 0;
	{
		CUDPReaderWriter socket("127.0.0.1", 0);
		ASSERT_TRUE(socket.open()) << "The first socket should bind successfully.";
		port = socket.getPort();
		ASSERT_NE(port, 0U) << "An ephemeral bind should allocate a nonzero port.";
	}
	CUDPReaderWriter replacement("127.0.0.1", port);
	ASSERT_TRUE(replacement.open()) << "Destroying the first socket should release its port.";
	EXPECT_EQ(replacement.getPort(), port) << "The replacement socket should bind to the released port.";
}
}
