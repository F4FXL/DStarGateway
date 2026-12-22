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

#include "DPlusHandler.h"
#include <gtest/gtest.h>
#include <memory>
#include <unistd.h>

namespace {
class Callback : public IReflectorCallback {
public:
	unsigned int links = 0U, headers = 0U, audio = 0U, refused = 0U;
	bool process(CHeaderData&, DIRECTION, AUDIO_SOURCE) override { ++headers; return true; }
	bool process(CAMBEData&, DIRECTION, AUDIO_SOURCE) override { ++audio; return true; }
	void linkUp(DSTAR_PROTOCOL, const std::string&) override { ++links; }
	void linkRefused(DSTAR_PROTOCOL, const std::string&) override { ++refused; }
	bool linkFailed(DSTAR_PROTOCOL, const std::string&, bool) override { return false; }
};

class DPlusEndpoints : public ::testing::Test {
protected:
	std::unique_ptr<CDPlusProtocolHandlerPool> pool;

	void SetUp() override
	{
		CDPlusHandler::initialise(4U);
		CDPlusHandler::setCallsign("F5ZEE  G");
		CDPlusHandler::setMaxDongles(3U);
		CDPlusHandler::setDPlusLogin("F4FXL");
	}

	void TearDown() override
	{
		CDPlusHandler::finalise();
	}

	void checkLink(const std::string& host, bool busy = false)
	{
		CUDPReaderWriter remote(host, 0), probe(host, 0);
		ASSERT_TRUE(remote.open());
		ASSERT_TRUE(probe.open());
		const unsigned int port = probe.getPort();
		ASSERT_GT(port, 1U);
		probe.close();
		const CIPAddress ip(host);
		const CIPEndpoint peer(ip, remote.getPort());
		pool.reset(new CDPlusProtocolHandlerPool(port - 1U, ip.isIPv4() ? host : "", ip.isIPv6() ? host : ""));
		CDPlusHandler::setDPlusProtocolHandlerPool(pool.get());
		Callback callback;
		unsigned int local = 0U;
		CDPlusHandler::link(&callback, "F5ZEE  B", "REF999 A", peer, local);
		ASSERT_EQ(local, port);
		const CIPEndpoint target(ip, local);
		unsigned char raw[100] = {};
		CIPEndpoint sender;
		ASSERT_EQ(remote.read(raw, sizeof(raw), sender), 5);
		ASSERT_EQ(sender, target);
		ASSERT_EQ(raw[4], 1U);

		// The reflector echoes LINK1 and receives the gateway login (LINK2).
		ASSERT_TRUE(remote.write(raw, 5U, target));
		ASSERT_EQ(pool->read(), DP_CONNECT);
		std::unique_ptr<CConnectData> challenge(pool->readConnect());
		ASSERT_TRUE(challenge);
		ASSERT_EQ(challenge->getType(), CT_LINK1);
		CDPlusHandler::process(*challenge);
		EXPECT_EQ(callback.links, 0U);
		ASSERT_EQ(remote.read(raw, sizeof(raw), sender), 28);
		EXPECT_EQ(sender, target);
		EXPECT_EQ(std::string(reinterpret_cast<char*>(raw + 4), 5), "F4FXL");

		CConnectData ack(busy ? CT_NAK : CT_ACK, target);
		auto size = ack.getDPlusData(raw, sizeof(raw));
		CConnectData wrong;
		ASSERT_TRUE(wrong.setDPlusData(raw, size, peer, local - 1U));
		CDPlusHandler::process(wrong);
		ASSERT_TRUE(wrong.setDPlusData(raw, size, CIPEndpoint(ip, peer.getPort() == 1U ? 2U : 1U), local));
		CDPlusHandler::process(wrong);
		EXPECT_EQ(callback.links, 0U);

		ASSERT_TRUE(remote.write(raw, size, target));
		ASSERT_EQ(pool->read(), DP_CONNECT);
		std::unique_ptr<CConnectData> reply(pool->readConnect());
		ASSERT_TRUE(reply);
		EXPECT_EQ(reply->getDestination(), peer);
		CDPlusHandler::process(*reply);
		if (busy) {
			EXPECT_EQ(callback.links, 0U);
			EXPECT_EQ(callback.refused, 1U);
			ASSERT_EQ(remote.read(raw, sizeof(raw), sender), 5);
			EXPECT_EQ(sender, target);
			EXPECT_EQ(raw[4], 0U);
			auto* next = pool->getHandler();
			ASSERT_NE(next, nullptr);
			EXPECT_EQ(next->getPort(), local);
			pool->release(next);
			return;
		}
		ASSERT_EQ(callback.links, 1U);

		CHeaderData header;
		header.setId(42U);
		header.setRepeaters("F5ZEE  B", "REF999 A");
		size = header.getDPlusData(raw, sizeof(raw), true);
		ASSERT_TRUE(remote.write(raw, size, target));
		ASSERT_EQ(pool->read(), DP_HEADER);
		std::unique_ptr<CHeaderData> received(pool->readHeader());
		ASSERT_TRUE(received);
		EXPECT_EQ(received->getDestination(), peer);
		CDPlusHandler::process(*received);
		EXPECT_EQ(callback.headers, 1U);

		CAMBEData data;
		data.setId(42U);
		data.setSeq(1U);
		unsigned char payload[DV_FRAME_LENGTH_BYTES] = {};
		data.setData(payload, sizeof(payload));
		size = data.getDPlusData(raw, sizeof(raw));
		ASSERT_TRUE(remote.write(raw, size, target));
		ASSERT_EQ(pool->read(), DP_AMBE);
		std::unique_ptr<CAMBEData> audio(pool->readAMBE());
		ASSERT_TRUE(audio);
		EXPECT_EQ(audio->getDestination(), peer);
		CDPlusHandler::process(*audio);
		EXPECT_EQ(callback.audio, 1U);

		data.setEnd(true);
		size = data.getDPlusData(raw, sizeof(raw));
		ASSERT_EQ(size, 32U);
		ASSERT_TRUE(remote.write(raw, size, target));
		ASSERT_EQ(pool->read(), DP_AMBE);
		audio.reset(pool->readAMBE());
		ASSERT_TRUE(audio);
		EXPECT_TRUE(audio->isEnd());
		CDPlusHandler::process(*audio);
		EXPECT_EQ(callback.audio, 2U);

		CDPlusHandler::unlink(&callback);
		ASSERT_EQ(remote.read(raw, sizeof(raw), sender), 5);
		EXPECT_EQ(sender, target);
		EXPECT_EQ(raw[4], 0U);
		// Local unlink sends twice and releases the socket immediately.
		ASSERT_EQ(remote.read(raw, sizeof(raw), sender), 5);
		EXPECT_EQ(sender, target);
		EXPECT_EQ(raw[4], 0U);
		auto* next = pool->getHandler();
		ASSERT_NE(next, nullptr);
		EXPECT_EQ(next->getPort(), local);
		pool->release(next);
	}
};

TEST_F(DPlusEndpoints, IPv4Link)
{
	checkLink("127.0.0.1");
}

class DPlusIPv6 : public DPlusEndpoints {
protected:
	void SetUp() override
	{
		DPlusEndpoints::SetUp();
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

TEST_F(DPlusIPv6, IPv6Link)
{
	checkLink("::1");
}

TEST_F(DPlusIPv6, BusyReleasesSocket)
{
	checkLink("::1", true);
}

TEST_F(DPlusIPv6, DualStackDonglesAndNat)
{
	CDPlusProtocolHandler incoming(0U, "127.0.0.1", "::1");
	ASSERT_TRUE(incoming.open());
	CDPlusHandler::setDPlusProtocolIncoming(&incoming);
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

		for (auto type : {CT_LINK1, CT_LINK2}) {
			CConnectData request("F4FXL  B", type, target);
			const auto size = request.getDPlusData(raw, sizeof(raw));
			ASSERT_TRUE(remote.write(raw, size, target));
			ASSERT_EQ(incoming.read(), DP_CONNECT);
			std::unique_ptr<CConnectData> message(incoming.readConnect());
			ASSERT_TRUE(message);
			ASSERT_EQ(message->getDestination(), peer);
			EXPECT_EQ(message->getType(), type);
			CDPlusHandler::process(*message);
			const int length = remote.read(raw, sizeof(raw), sender);
			ASSERT_EQ(length, type == CT_LINK1 ? 5 : 8);
			EXPECT_EQ(sender, target);
			CConnectData reply;
			ASSERT_TRUE(reply.setDPlusData(raw, length, sender, remote.getPort()));
			EXPECT_EQ(reply.getType(), type == CT_LINK1 ? CT_LINK1 : CT_ACK);
		}
		CPollData request(target);
		const auto size = request.getDPlusData(raw, sizeof(raw));
		ASSERT_TRUE(remote.write(raw, size, target));
		ASSERT_EQ(incoming.read(), DP_POLL);
		std::unique_ptr<CPollData> poll(incoming.readPoll());
		ASSERT_TRUE(poll);
		EXPECT_EQ(poll->getDestination(), peer);
		CDPlusHandler::process(*poll);
	}
	EXPECT_EQ(CDPlusHandler::getDongles(), "P:F4FXL  B  P:F4FXL  B  ");
}

TEST_F(DPlusEndpoints, IgnoreTruncatedFrames)
{
	CDPlusProtocolHandler incoming(0U, "127.0.0.1");
	ASSERT_TRUE(incoming.open());
	CUDPReaderWriter remote("127.0.0.1", 0U);
	ASSERT_TRUE(remote.open());
	const CIPEndpoint target(CIPAddress("127.0.0.1"), incoming.getPort());
	unsigned char raw[60] = {};
	CHeaderData header;
	ASSERT_EQ(header.getDPlusData(raw, sizeof(raw), true), 58U);
	for (auto length : {1U, 5U, 28U, 29U, 57U})
		ASSERT_TRUE(remote.write(raw, length, target));
	CPollData request(target);
	const auto size = request.getDPlusData(raw, sizeof(raw));
	ASSERT_TRUE(remote.write(raw, size, target));
	EXPECT_EQ(incoming.read(), DP_POLL);
}

TEST_F(DPlusEndpoints, UnsupportedFamilyDoesNotReservePort)
{
	pool.reset(new CDPlusProtocolHandlerPool(DPLUS_PORT, "127.0.0.1"));
	CDPlusHandler::setDPlusProtocolHandlerPool(pool.get());
	Callback callback;
	unsigned int port = 1U;
	CDPlusHandler::link(&callback, "F5ZEE  B", "REF999 A", CIPEndpoint(CIPAddress("::1"), DPLUS_PORT), port);
	EXPECT_EQ(port, 0U);
	auto* handler = pool->getHandler();
	ASSERT_NE(handler, nullptr);
	EXPECT_EQ(handler->getPort(), DPLUS_PORT + 1U);
	pool->release(handler);
}
}
