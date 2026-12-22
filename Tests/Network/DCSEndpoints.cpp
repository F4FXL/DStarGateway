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

#include "DCSHandler.h"
#include <gtest/gtest.h>
#include <memory>
#include <unistd.h>

namespace {
class Callback : public IReflectorCallback {
public:
	std::string linked;
	unsigned int headers = 0U, audio = 0U, refused = 0U;
	bool process(CHeaderData&, DIRECTION, AUDIO_SOURCE source) override
	{
		if (source == AS_DCS)
			++headers;
		return true;
	}
	bool process(CAMBEData&, DIRECTION, AUDIO_SOURCE) override { ++audio; return true; }
	void linkUp(DSTAR_PROTOCOL, const std::string& callsign) override { linked = callsign; }
	void linkRefused(DSTAR_PROTOCOL, const std::string&) override { ++refused; }
	bool linkFailed(DSTAR_PROTOCOL, const std::string&, bool) override { return false; }
};

class DCSEndpoints : public ::testing::Test {
protected:
	const std::string repeater = "F5ZEE  B";
	const std::string reflector = "DCS208 A";
	std::unique_ptr<CDCSProtocolHandlerPool> pool;
	Callback callback;
	unsigned int localPort = 0U;

	void SetUp() override { CDCSHandler::initialise(4U); }
	void TearDown() override { CDCSHandler::finalise(); }

	void openPool(const std::string& host)
	{
		CUDPReaderWriter probe(host, 0U);
		ASSERT_TRUE(probe.open());
		localPort = probe.getPort();
		ASSERT_GT(localPort, 1U);
		probe.close();
		const CIPAddress ip(host);
		pool.reset(new CDCSProtocolHandlerPool(localPort - 1U, ip.isIPv4() ? host : "", ip.isIPv6() ? host : ""));
		CDCSHandler::setDCSProtocolHandlerPool(pool.get());
	}

	void checkLink(const std::string& host, const std::string& gateway, bool reject = false)
	{
		CUDPReaderWriter remote(host, 0U);
		ASSERT_TRUE(remote.open());
		ASSERT_NO_FATAL_FAILURE(openPool(host));
		const CIPAddress ip(host);
		const CIPEndpoint peer(ip, remote.getPort());
		ASSERT_TRUE(CDCSHandler::link(&callback, repeater, gateway, peer));
		unsigned char raw[520] = {};
		CIPEndpoint target;
		ASSERT_EQ(remote.read(raw, sizeof(raw), target), 519);
		ASSERT_EQ(target.getAddress(), ip);
		CConnectData request;
		ASSERT_TRUE(request.setDCSData(raw, 519U, target, peer.getPort()));
		EXPECT_EQ(request.getType(), CT_LINK1);
		EXPECT_EQ(request.getReflector(), gateway);
		EXPECT_EQ(request.getRepeater(), repeater);

		CConnectData response(repeater, reflector, reject ? CT_NAK : CT_ACK, target);
		auto size = response.getDCSData(raw, sizeof(raw));
		ASSERT_EQ(size, 14U);
		CConnectData wrong;
		ASSERT_TRUE(wrong.setDCSData(raw, size, peer, target.getPort() - 1U));
		CDCSHandler::process(wrong);
		ASSERT_TRUE(wrong.setDCSData(raw, size, CIPEndpoint(ip, 1U), target.getPort()));
		CDCSHandler::process(wrong);
		EXPECT_TRUE(callback.linked.empty());
		EXPECT_EQ(callback.refused, 0U);
		ASSERT_TRUE(remote.write(raw, size, target));
		ASSERT_EQ(pool->read(), DC_CONNECT);
		std::unique_ptr<CConnectData> reply(pool->readConnect());
		ASSERT_TRUE(reply);
		ASSERT_EQ(reply->getDestination(), peer);
		CDCSHandler::process(*reply);
		if (reject) {
			EXPECT_EQ(callback.refused, 1U);
			auto* next = pool->getHandler();
			ASSERT_NE(next, nullptr);
			EXPECT_EQ(next->getPort(), target.getPort());
			pool->release(next);
			return;
		}
		EXPECT_EQ(callback.linked, gateway);

		CPollData poll(reflector, repeater, DIR_INCOMING, target);
		size = poll.getDCSData(raw, sizeof(raw));
		ASSERT_EQ(size, 22U);
		ASSERT_TRUE(remote.write(raw, size, target));
		ASSERT_EQ(pool->read(), DC_POLL);
		std::unique_ptr<CPollData> incoming(pool->readPoll());
		ASSERT_TRUE(incoming);
		CDCSHandler::process(*incoming);
		CIPEndpoint sender;
		ASSERT_EQ(remote.read(raw, sizeof(raw), sender), 17);
		ASSERT_EQ(sender, target);
		CPollData pong;
		ASSERT_TRUE(pong.setDCSData(raw, 17U, sender, peer.getPort()));
		EXPECT_EQ(pong.getData1(), repeater);
		EXPECT_EQ(pong.getData2(), reflector);

		CAMBEData data;
		data.setId(42U);
		unsigned char payload[DV_FRAME_LENGTH_BYTES] = {0x42};
		data.setData(payload, sizeof(payload));
		data.getHeader().setRepeaters(repeater, reflector);
		for (unsigned int seq = 0U; seq < 2U; ++seq) {
			data.setSeq(seq);
			data.setEnd(seq == 1U);
			size = data.getDCSData(raw, sizeof(raw));
			ASSERT_TRUE(remote.write(raw, size, target));
			ASSERT_EQ(pool->read(), DC_DATA);
			std::unique_ptr<CAMBEData> received(pool->readData());
			ASSERT_TRUE(received);
			EXPECT_EQ(received->getDestination(), peer);
			EXPECT_EQ(received->getHeader().getDestination(), peer);
			EXPECT_EQ(received->getHeader().getMyPort(), target.getPort());
			EXPECT_EQ(received->isEnd(), seq == 1U);
			CDCSHandler::process(*received);
		}
		EXPECT_EQ(callback.headers, 1U);
		EXPECT_EQ(callback.audio, 2U);

		CDCSHandler::writeHeader(&callback, data.getHeader(), DIR_OUTGOING);
		CDCSHandler::writeAMBE(&callback, data, DIR_OUTGOING);
		ASSERT_EQ(remote.read(raw, sizeof(raw), sender), 100);
		EXPECT_EQ(sender, target);
		EXPECT_EQ(raw[46], 0x42);
		CDCSHandler::unlink(&callback);
		ASSERT_EQ(remote.read(raw, sizeof(raw), sender), 19);
		EXPECT_EQ(sender, target);
	}
};

TEST_F(DCSEndpoints, IPv4Link)
{
	checkLink("127.0.0.1", reflector);
}

TEST_F(DCSEndpoints, UnsupportedFamilyReleasesPort)
{
	ASSERT_NO_FATAL_FAILURE(openPool("127.0.0.1"));
	ASSERT_FALSE(CDCSHandler::link(&callback, repeater, reflector, CIPEndpoint(CIPAddress("::1"), DCS_PORT)));
	EXPECT_TRUE(callback.linked.empty());
	auto* next = pool->getHandler();
	ASSERT_NE(next, nullptr);
	EXPECT_EQ(next->getPort(), localPort);
	pool->release(next);
}

class DCSIPv6 : public DCSEndpoints {
protected:
	void SetUp() override
	{
		DCSEndpoints::SetUp();
		int fd = ::socket(AF_INET6, SOCK_DGRAM, 0);
		if (fd < 0 && (errno == EAFNOSUPPORT || errno == EPROTONOSUPPORT))
			GTEST_SKIP() << "IPv6 unavailable";
		ASSERT_GE(fd, 0);
		sockaddr_in6 addr{};
		addr.sin6_family = AF_INET6;
		addr.sin6_addr = in6addr_loopback;
		int result = ::bind(fd, reinterpret_cast<sockaddr*>(&addr), sizeof(addr));
		int error = errno;
		::close(fd);
		if (result < 0 && error == EADDRNOTAVAIL)
			GTEST_SKIP() << "IPv6 loopback unavailable";
		ASSERT_EQ(result, 0);
	}
};

TEST_F(DCSIPv6, XLXLink)
{
	checkLink("::1", "XLX208 A");
}

TEST_F(DCSIPv6, RefusalReleasesPort)
{
	checkLink("::1", reflector, true);
}

TEST_F(DCSIPv6, XLXAddressUpdatePreservesPorts)
{
	CUDPReaderWriter remote("127.0.0.1", "::1", 0U);
	CUDPReaderWriter probe("127.0.0.1", "::1", 0U);
	ASSERT_TRUE(remote.open());
	ASSERT_TRUE(probe.open());
	localPort = probe.getPort();
	ASSERT_GT(localPort, 1U);
	probe.close();
	pool.reset(new CDCSProtocolHandlerPool(localPort - 1U, "127.0.0.1", "::1"));
	CDCSHandler::setDCSProtocolHandlerPool(pool.get());
	const CIPEndpoint peer(CIPAddress("127.0.0.1"), remote.getPort());
	ASSERT_TRUE(CDCSHandler::link(&callback, repeater, "XLX208 A", peer));
	unsigned char raw[520] = {};
	CIPEndpoint sender;
	ASSERT_EQ(remote.read(raw, sizeof(raw), sender), 519);
	EXPECT_EQ(sender, CIPEndpoint(CIPAddress("127.0.0.1"), localPort));

	CDCSHandler::gatewayUpdate("XLX208 G", "::1");
	CDCSHandler::gatewayUpdate("XLX208 G", "invalid");
	CDCSHandler::unlink(&callback);
	ASSERT_EQ(remote.read(raw, sizeof(raw), sender), 19);
	EXPECT_EQ(sender, CIPEndpoint(CIPAddress("::1"), localPort));
}

TEST_F(DCSIPv6, IncomingLinkToUnknownModule)
{
	CDCSProtocolHandler incoming(0U, "", "::1");
	ASSERT_TRUE(incoming.open());
	CDCSHandler::setDCSProtocolIncoming(&incoming);
	CDCSProtocolHandler remote(0U, "", "::1");
	ASSERT_TRUE(remote.open());
	const CIPEndpoint target(CIPAddress("::1"), incoming.getPort());
	ASSERT_TRUE(remote.writeConnect(CConnectData(repeater, reflector, CT_LINK1, target)));
	ASSERT_EQ(incoming.read(), DC_CONNECT);
	std::unique_ptr<CConnectData> request(incoming.readConnect());
	ASSERT_TRUE(request);
	CDCSHandler::process(*request);
	ASSERT_EQ(remote.read(), DC_CONNECT);
	std::unique_ptr<CConnectData> reply(remote.readConnect());
	ASSERT_TRUE(reply);
	EXPECT_EQ(reply->getType(), CT_NAK);
	EXPECT_EQ(reply->getDestination(), target);
}
}
