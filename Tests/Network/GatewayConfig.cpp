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

#include "../../DStarGateway/DStarGatewayConfig.h"
#include "UDPReaderWriter.h"
#include <gtest/gtest.h>
#include <fstream>
#include <unistd.h>

namespace {
class GatewayNetwork : public ::testing::Test {
protected:
	char path[64] = "/tmp/dstargateway-test-XXXXXX";
	TGateway gateway{};
	TNetwork network{};

	void SetUp() override
	{
		int fd = mkstemp(path);
		ASSERT_GE(fd, 0);
		::close(fd);
	}

	void TearDown() override { ::unlink(path); }

	bool load(const std::string& settings)
	{
		std::ofstream file(path);
		file << "[Gateway]\ncallsign=F5ZEE\n" << settings
		     << "\n[Repeater_1]\nenabled=true\ntype=hb\n";
		file.close();
		if (!file) {
			ADD_FAILURE() << "Cannot write test configuration";
			return false;
		}
		CDStarGatewayConfig config(path);
		if (!config.load())
			return false;
		config.getGateway(gateway);
		config.getNetwork(network);
		return true;
	}
};

TEST_F(GatewayNetwork, DefaultsToIPv4)
{
	ASSERT_TRUE(load(""));
	EXPECT_EQ(network.ipMode, IPM_IPV4);
	EXPECT_EQ(network.address4, "0.0.0.0");
	EXPECT_TRUE(network.address6.empty());
	EXPECT_FALSE(network.preferIPv6);
	EXPECT_EQ(gateway.hbAddress, "127.0.0.1");
}

TEST_F(GatewayNetwork, EmptyAddress4PreservesLegacyBind)
{
	ASSERT_TRUE(load("address=127.0.0.1\naddress4="));
	EXPECT_EQ(network.address4, "127.0.0.1");
}

TEST_F(GatewayNetwork, ExplicitAddress4Wins)
{
	ASSERT_TRUE(load("address=0.0.0.0\naddress4=192.0.2.1"));
	EXPECT_EQ(network.address4, "192.0.2.1");
}

TEST_F(GatewayNetwork, FullLengthIPv6)
{
	ASSERT_TRUE(load("ipMode=IPv6\naddress6=2001:0db8:0123:4567:89ab:cdef:0123:4567"));
	EXPECT_EQ(network.ipMode, IPM_IPV6);
	EXPECT_TRUE(network.address4.empty());
	EXPECT_EQ(network.address6, "2001:0db8:0123:4567:89ab:cdef:0123:4567");
}

TEST_F(GatewayNetwork, RejectsInvalidConfiguration)
{
	for (auto setting : {"ipMode=both", "address4=::1", "address6=192.0.2.2",
	                     "address=bad", "preferIPv6=maybe", "address6=[::1]"}) {
		SCOPED_TRACE(setting);
		EXPECT_FALSE(load(setting));
	}
}

TEST_F(GatewayNetwork, DualDefaults)
{
	ASSERT_TRUE(load("ipMode=dual"));
	EXPECT_EQ(network.address4, "0.0.0.0");
	EXPECT_EQ(network.address6, "::");
}

TEST_F(GatewayNetwork, InvalidBindingsDoNotFallBackToWildcard)
{
	EXPECT_FALSE(CUDPReaderWriter("", "", 0).open());
	EXPECT_FALSE(CUDPReaderWriter("::1", "", 0).open());
	EXPECT_FALSE(CUDPReaderWriter("", "127.0.0.1", 0).open());
	EXPECT_FALSE(CUDPReaderWriter("127.0.0.1", "invalid", 0).open());
}

TEST_F(GatewayNetwork, IPv4Only)
{
	ASSERT_TRUE(load("ipMode=ipv4\naddress4=127.0.0.1"));
	CUDPReaderWriter socket(network.address4, network.address6, 0);
	ASSERT_TRUE(socket.open());
	unsigned char data = 1;
	ASSERT_TRUE(socket.write(&data, 1, CIPEndpoint(CIPAddress(network.address4), socket.getPort())));
	EXPECT_FALSE(socket.write(&data, 1, CIPEndpoint(CIPAddress("::1"), socket.getPort())));
}

class GatewayNetworkIPv6 : public GatewayNetwork {
	void SetUp() override
	{
		GatewayNetwork::SetUp();
		if (HasFatalFailure())
			return;
		// Probe the OS independently from the socket implementation under test.
		int fd = ::socket(AF_INET6, SOCK_DGRAM, 0);
		if (fd < 0 && (errno == EAFNOSUPPORT || errno == EPROTONOSUPPORT))
			GTEST_SKIP() << "IPv6 unavailable";
		ASSERT_GE(fd, 0);
		sockaddr_in6 local{};
		local.sin6_family = AF_INET6;
		local.sin6_addr = in6addr_loopback;
		int result = ::bind(fd, reinterpret_cast<sockaddr*>(&local), sizeof(local));
		int error = errno;
		::close(fd);
		if (result < 0 && error == EADDRNOTAVAIL)
			GTEST_SKIP() << "IPv6 loopback unavailable";
		ASSERT_EQ(result, 0);
	}
};

TEST_F(GatewayNetworkIPv6, IPv6Only)
{
	ASSERT_TRUE(load("ipMode=ipv6\naddress6=::1"));
	CUDPReaderWriter socket(network.address4, network.address6, 0);
	ASSERT_TRUE(socket.open());
	unsigned char data = 2;
	ASSERT_TRUE(socket.write(&data, 1, CIPEndpoint(CIPAddress(network.address6), socket.getPort())));
	EXPECT_FALSE(socket.write(&data, 1, CIPEndpoint(CIPAddress("127.0.0.1"), socket.getPort())));
}

TEST_F(GatewayNetworkIPv6, DualStackSamePort)
{
	ASSERT_TRUE(load("ipMode=DUAL\naddress4=127.0.0.1\naddress6=::1\npreferIPv6=true"));
	EXPECT_EQ(network.ipMode, IPM_DUAL);
	EXPECT_TRUE(network.preferIPv6);
	CUDPReaderWriter socket(network.address4, network.address6, 0);
	ASSERT_TRUE(socket.open());
	for (const auto& address : {network.address4, network.address6}) {
		CIPEndpoint destination(CIPAddress(address), socket.getPort()), sender;
		unsigned char data = 3;
		ASSERT_TRUE(socket.write(&data, 1, destination));
		int size = 0;
		for (int i = 0; i < 500 && size == 0; ++i) {
			size = socket.read(&data, 1, sender);
			if (size == 0)
				usleep(1000);
		}
		ASSERT_EQ(size, 1);
		EXPECT_EQ(sender, destination);
	}
}
}
