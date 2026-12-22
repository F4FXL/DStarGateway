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

#include "DExtraHandler.h"
#include <gtest/gtest.h>
#include <memory>
#include <unistd.h>

namespace {
class Callback : public IReflectorCallback {
public:
	unsigned int links = 0U, headers = 0U, audio = 0U;
	bool process(CHeaderData&, DIRECTION, AUDIO_SOURCE) override { ++headers; return true; }
	bool process(CAMBEData&, DIRECTION, AUDIO_SOURCE) override { ++audio; return true; }
	void linkUp(DSTAR_PROTOCOL, const std::string&) override { ++links; }
	void linkRefused(DSTAR_PROTOCOL, const std::string&) override {}
	bool linkFailed(DSTAR_PROTOCOL, const std::string&, bool) override { return false; }
};

class DExtraEndpoints : public ::testing::Test {
protected:
	std::unique_ptr<CDExtraProtocolHandlerPool> pool;

	void SetUp() override
	{
		CDExtraHandler::initialise(4U);
		CDExtraHandler::setCallsign("F5ZEE  G");
		CDExtraHandler::setMaxDongles(3U);
	}

	void TearDown() override
	{
		CDExtraHandler::finalise();
	}

	void checkLink(const std::string& host)
	{
		CUDPReaderWriter remote(host, 0), probe(host, 0);
		ASSERT_TRUE(remote.open());
		ASSERT_TRUE(probe.open());
		const unsigned int port = probe.getPort();
		ASSERT_GT(port, 1U);
		probe.close();
		const CIPAddress ip(host);
		const CIPEndpoint peer(ip, remote.getPort());
		pool.reset(new CDExtraProtocolHandlerPool(port - 1U, ip.isIPv4() ? host : "", ip.isIPv6() ? host : ""));
		CDExtraHandler::setDExtraProtocolHandlerPool(pool.get());
		Callback callback;
		unsigned int local = 0U;
		CDExtraHandler::link(&callback, "F5ZEE  B", "XRF999 A", peer, local);
		ASSERT_EQ(local, port);
		const CIPEndpoint target(ip, local);
		unsigned char raw[100] = {};
		CIPEndpoint sender;
		ASSERT_EQ(remote.read(raw, sizeof(raw), sender), 11);
		EXPECT_EQ(sender, target);

		CConnectData ack("F5ZEE  B", "XRF999 A", CT_ACK, target);
		auto size = ack.getDExtraData(raw, sizeof(raw));
		CConnectData wrong;
		ASSERT_TRUE(wrong.setDExtraData(raw, size, peer, local - 1U));
		CDExtraHandler::process(wrong);
		ASSERT_TRUE(wrong.setDExtraData(raw, size, CIPEndpoint(ip, peer.getPort() == 1U ? 2U : 1U), local));
		CDExtraHandler::process(wrong);
		EXPECT_EQ(callback.links, 0U);

		ASSERT_TRUE(remote.write(raw, size, target));
		ASSERT_EQ(pool->read(), DE_CONNECT);
		std::unique_ptr<CConnectData> reply(pool->readConnect());
		ASSERT_TRUE(reply);
		EXPECT_EQ(reply->getDestination(), peer);
		CDExtraHandler::process(*reply);
		ASSERT_EQ(callback.links, 1U);

		CHeaderData header;
		header.setId(42U);
		header.setRepeaters("F5ZEE  B", "XRF999 A");
		size = header.getDExtraData(raw, sizeof(raw), true);
		ASSERT_TRUE(remote.write(raw, size, target));
		ASSERT_EQ(pool->read(), DE_HEADER);
		std::unique_ptr<CHeaderData> received(pool->readHeader());
		ASSERT_TRUE(received);
		EXPECT_EQ(received->getDestination(), peer);
		CDExtraHandler::process(*received);
		EXPECT_EQ(callback.headers, 1U);

		CAMBEData data;
		data.setId(42U);
		data.setSeq(1U);
		unsigned char payload[DV_FRAME_LENGTH_BYTES] = {};
		data.setData(payload, sizeof(payload));
		size = data.getDExtraData(raw, sizeof(raw));
		ASSERT_TRUE(remote.write(raw, size, target));
		ASSERT_EQ(pool->read(), DE_AMBE);
		std::unique_ptr<CAMBEData> audio(pool->readAMBE());
		ASSERT_TRUE(audio);
		EXPECT_EQ(audio->getDestination(), peer);
		CDExtraHandler::process(*audio);
		EXPECT_EQ(callback.audio, 1U);
	}
};

TEST_F(DExtraEndpoints, IPv4Link)
{
	checkLink("127.0.0.1");
}

class DExtraIPv6 : public DExtraEndpoints {
protected:
	void SetUp() override
	{
		DExtraEndpoints::SetUp();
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

TEST_F(DExtraIPv6, IPv6Link)
{
	checkLink("::1");
}

TEST_F(DExtraIPv6, DualStackDonglesAndNat)
{
	CDExtraProtocolHandler incoming(0U, "127.0.0.1", "::1");
	ASSERT_TRUE(incoming.open());
	CDExtraHandler::setDExtraProtocolIncoming(&incoming);
	CUDPReaderWriter remote("127.0.0.1", "::1", 0U);
	ASSERT_TRUE(remote.open());
	for (const char* host : {"127.0.0.1", "::1"}) {
		const CIPEndpoint target(CIPAddress(host), incoming.getPort());
		const CIPEndpoint peer(CIPAddress(host), remote.getPort());
		unsigned char raw[32] = {};
		CIPEndpoint sender;
		incoming.traverseNat(host, peer.getPort());
		ASSERT_EQ(remote.read(raw, sizeof(raw), sender), 1);
		EXPECT_EQ(sender, target);
		EXPECT_EQ(raw[0], 0U);

		const unsigned char request[] = "F4FXL   \x01";
		ASSERT_TRUE(remote.write(request, 9U, target));
		ASSERT_EQ(incoming.read(), DE_POLL);
		std::unique_ptr<CPollData> poll(incoming.readPoll());
		ASSERT_TRUE(poll);
		EXPECT_EQ(poll->getDestination(), peer);
		CDExtraHandler::process(*poll);
		ASSERT_EQ(remote.read(raw, sizeof(raw), sender), 9);
		EXPECT_EQ(sender, target);
		CDExtraHandler::process(*poll);
		EXPECT_EQ(remote.read(raw, sizeof(raw), sender), 0);
	}
	EXPECT_EQ(CDExtraHandler::getDongles(), "X:F4FXL     X:F4FXL     ");
}

TEST_F(DExtraEndpoints, UnsupportedFamilyDoesNotReservePort)
{
	pool.reset(new CDExtraProtocolHandlerPool(DEXTRA_PORT, "127.0.0.1"));
	CDExtraHandler::setDExtraProtocolHandlerPool(pool.get());
	Callback callback;
	unsigned int port = 1U;
	CDExtraHandler::link(&callback, "F5ZEE  B", "XRF999 A", CIPEndpoint(CIPAddress("::1"), DEXTRA_PORT), port);
	EXPECT_EQ(port, 0U);
	auto* handler = pool->getHandler();
	ASSERT_NE(handler, nullptr);
	EXPECT_EQ(handler->getPort(), DEXTRA_PORT + 1U);
	pool->release(handler);
}
}
