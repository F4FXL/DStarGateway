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
	std::vector<TRepeater> repeaters;

	void SetUp() override
	{
		int fd = mkstemp(path);
		ASSERT_GE(fd, 0);
		::close(fd);
	}

	void TearDown() override { ::unlink(path); }

	bool load(const std::string& settings,
	          const std::string& modules = "[Repeater_1]\nenabled=true\ntype=hb\n")
	{
		std::ofstream file(path);
		file << "[Gateway]\ncallsign=F5ZEE\n" << settings
		     << '\n' << modules;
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
		repeaters.resize(config.getRepeaterCount());
		for (unsigned int i = 0; i < repeaters.size(); ++i)
			config.getRepeater(i, repeaters[i]);
		return true;
	}
};

TEST_F(GatewayNetwork, RepeaterIPv4Defaults)
{
	ASSERT_TRUE(load("hbAddress=\nicomAddress=",
		"[Repeater_1]\nenabled=true\ntype=hb\naddress=\n"
		"[Repeater_2]\nenabled=true\ntype=icom\n"));
	ASSERT_EQ(repeaters.size(), 2U);
	EXPECT_EQ(gateway.hbAddress, "127.0.0.1");
	EXPECT_EQ(gateway.icomAddress, "127.0.0.1");
	EXPECT_EQ(repeaters[0].address, "127.0.0.1");
	EXPECT_EQ(repeaters[1].address, "127.0.0.1");
}

TEST_F(GatewayNetwork, LocalIPv6DefaultsAreIndependentOfGatewayMode)
{
	ASSERT_TRUE(load("ipMode=ipv4\nhbAddress=::1\nicomAddress=::",
		"[Repeater_1]\nenabled=true\ntype=hb\n"
		"[Repeater_2]\nenabled=true\ntype=icom\naddress=\n"));
	ASSERT_EQ(repeaters.size(), 2U);
	EXPECT_EQ(repeaters[0].address, "::1");
	EXPECT_EQ(repeaters[1].address, "::1");
}

TEST_F(GatewayNetwork, LongIPv6LiteralsForBothControllers)
{
	const std::string local = "2001:0db8:0123:4567:89ab:cdef:0123:4567";
	const std::string peer = "2001:0db8:0123:4567:89ab:cdef:0123:4568";
	for (const std::string type : {"hb", "icom"}) {
		ASSERT_TRUE(load(type + "Address=" + local,
			"[Repeater_1]\nenabled=true\ntype=" + type + "\naddress=" + peer));
		ASSERT_EQ(repeaters.size(), 1U);
		EXPECT_EQ(type == "hb" ? gateway.hbAddress : gateway.icomAddress, local);
		EXPECT_EQ(repeaters.front().address, peer);
	}
}

TEST_F(GatewayNetwork, DifferentControllersCanUseDifferentFamilies)
{
	ASSERT_TRUE(load("ipMode=dual\nhbAddress=::1\nicomAddress=172.16.0.20",
		"[Repeater_1]\nenabled=true\ntype=hb\naddress=::1\n"
		"[Repeater_2]\nenabled=true\ntype=icom\naddress=172.16.0.21\n"));
	ASSERT_EQ(repeaters.size(), 2U);
	EXPECT_EQ(repeaters[0].address, "::1");
	EXPECT_EQ(repeaters[1].address, "172.16.0.21");
}

TEST_F(GatewayNetwork, RejectMismatchedRepeaterFamilies)
{
	for (const std::string type : {"hb", "icom"}) {
		const std::string module = "[Repeater_1]\nenabled=true\ntype=" + type + "\naddress=";
		EXPECT_FALSE(load(type + "Address=::1", module + "127.0.0.1"));
		EXPECT_FALSE(load(type + "Address=127.0.0.1", module + "::1"));
	}
}

TEST_F(GatewayNetwork, RejectInvalidControllerAndDestinationLiterals)
{
	for (const std::string type : {"hb", "icom"}) {
		const std::string module = "[Repeater_1]\nenabled=true\ntype=" + type + "\naddress=";
		EXPECT_FALSE(load(type + "Address=2001:::1", module + "127.0.0.1"));
		EXPECT_FALSE(load("", module + "192.0.2.999"));
		EXPECT_FALSE(load("", module + "[::1]"));
	}
}

TEST_F(GatewayNetwork, CheckEveryEnabledModuleSharingASocket)
{
	const std::string modules = "[Repeater_1]\nenabled=true\ntype=hb\nband=B\naddress=::1\n"
	                            "[Repeater_2]\ntype=hb\nband=C\naddress=127.0.0.1\nenabled=";
	EXPECT_FALSE(load("hbAddress=::1", modules + "true"));
	ASSERT_TRUE(load("hbAddress=::1", modules + "false"));
	EXPECT_EQ(repeaters.size(), 1U);
}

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
