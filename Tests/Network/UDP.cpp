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
	EXPECT_TRUE(v4.isIPv4());
	EXPECT_TRUE(v6.isIPv6());
	EXPECT_TRUE(v4.isLoopback());
	EXPECT_TRUE(v6.isLoopback());
	EXPECT_FALSE(CIPAddress("bad").isValid());
	EXPECT_NE(CIPAddress("fe80::1%1"), CIPAddress("fe80::1%2"));
	EXPECT_EQ(CIPAddress("0:0:0:0:0:0:0:1"), v6);
	EXPECT_EQ(CIPEndpoint(v4, 30051).toString(), "127.0.0.1:30051");
	EXPECT_EQ(CIPEndpoint(v6, 30051).toString(), "[::1]:30051");
	EXPECT_NE(CIPEndpoint(v6, 1), CIPEndpoint(v6, 2));
	EXPECT_EQ(CIPAddress::resolve("::1"), std::vector<CIPAddress>{v6});
	EXPECT_TRUE(CIPAddress::resolve("").empty());
	EXPECT_FALSE(CIPAddress::resolve("localhost").empty());
}

TEST(Network, IPv4Compatibility)
{
	CUDPReaderWriter socket("127.0.0.1", 0);
	ASSERT_TRUE(socket.open());
	in_addr address = CUDPReaderWriter::lookup("127.0.0.1");
	unsigned int port = 42;
	unsigned char byte = 17;
	EXPECT_EQ(socket.read(&byte, 1, address, port), 0);
	EXPECT_EQ(port, 42U);
	ASSERT_TRUE(socket.write(&byte, 1, address, socket.getPort()));
	sockaddr_storage sender{};
	ASSERT_EQ(waitPacket([&]{ return socket.read(&byte, 1, sender); }), 1);
	EXPECT_EQ(sender.ss_family, AF_INET);
	ASSERT_TRUE(socket.write(&byte, 1, sender));
	ASSERT_EQ(waitPacket([&]{ return socket.read(&byte, 1, address, port); }), 1);
	EXPECT_EQ(ntohl(address.s_addr), INADDR_LOOPBACK);
	EXPECT_EQ(port, socket.getPort());
	EXPECT_EQ(byte, 17);
}

TEST(Network, DualStack)
{
	// Check OS support independently so a regression in open() fails this test.
	int fd = ::socket(AF_INET6, SOCK_DGRAM, 0);
	if (fd < 0 && (errno == EAFNOSUPPORT || errno == EPROTONOSUPPORT))
		GTEST_SKIP() << "IPv6 unavailable";
	ASSERT_GE(fd, 0);
	sockaddr_in6 local{};
	local.sin6_family = AF_INET6;
	local.sin6_addr = in6addr_loopback;
	int status = ::bind(fd, reinterpret_cast<sockaddr*>(&local), sizeof(local));
	int bindError = errno;
	::close(fd);
	if (status < 0 && bindError == EADDRNOTAVAIL)
		GTEST_SKIP() << "IPv6 loopback unavailable";
	ASSERT_EQ(status, 0);
	CUDPReaderWriter client("::1", 0);
	ASSERT_TRUE(client.open());
	CUDPReaderWriter server("127.0.0.1", 0);
	ASSERT_TRUE(server.openDualStack(v6));
	auto port = server.getPort();
	ASSERT_NE(port, 0U);
	unsigned char byte = 8;
	ASSERT_TRUE(client.write(&byte, 1, CIPEndpoint(v6, port)));
	ASSERT_TRUE(server.write(&byte, 1, CIPEndpoint(v4, port)));
	ASSERT_TRUE(server.write(&byte, 1, CIPEndpoint(v4, port)));
	CIPEndpoint sender;
	ASSERT_EQ(waitPacket([&]{ return server.read(&byte, 1, sender); }), 1);
	EXPECT_EQ(sender, CIPEndpoint(v4, port));
	ASSERT_EQ(waitPacket([&]{ return server.read(&byte, 1, sender); }), 1);
	ASSERT_EQ(sender, CIPEndpoint(v6, client.getPort()));
	ASSERT_TRUE(server.write(&byte, 1, sender));
	ASSERT_EQ(waitPacket([&]{ return client.read(&byte, 1, sender); }), 1);
	EXPECT_EQ(sender, CIPEndpoint(v6, port));
	EXPECT_EQ(byte, 8);
}

TEST(Network, FailedOpenAndReopen)
{
	EXPECT_FALSE(CUDPReaderWriter("invalid", 0).open());
	EXPECT_FALSE(CUDPReaderWriter("", 65536).open());
	CUDPReaderWriter socket("127.0.0.1", 0);
	ASSERT_TRUE(socket.open());
	EXPECT_FALSE(socket.openDualStack(v4));
	EXPECT_EQ(socket.getPort(), 0U);
	ASSERT_TRUE(socket.open());
	unsigned char byte = 1;
	EXPECT_FALSE(socket.write(&byte, 1, CIPEndpoint()));
	socket.close();
	socket.close();
	EXPECT_TRUE(socket.open());
}
}
