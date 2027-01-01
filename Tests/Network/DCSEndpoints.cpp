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
#include <cerrno>
#include <netinet/in.h>
#include <sys/socket.h>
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
	CIPAddress retryAddress;
	CIPAddress getReconnectAddress(DSTAR_PROTOCOL protocol, const CIPAddress&) const override
	{
		EXPECT_EQ(protocol, DP_DCS) << "Reconnection must keep the original protocol.";
		return retryAddress;
	}
	bool linkFailed(DSTAR_PROTOCOL, const std::string&, bool recoverable) override { return recoverable; }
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
		ASSERT_TRUE(probe.open()) << "The port probe should open on " << host;
		localPort = probe.getPort();
		ASSERT_GT(localPort, 1U) << "The probe should leave room for a valid pool base port.";
		probe.close();
		const CIPAddress ip(host);
		pool.reset(new CDCSProtocolHandlerPool(localPort - 1U, ip.isIPv4() ? host : "", ip.isIPv6() ? host : ""));
		CDCSHandler::setDCSProtocolHandlerPool(pool.get());
	}

	void checkLink(const std::string& host, const std::string& gateway, bool reject = false)
	{
		CUDPReaderWriter remote(host, 0U);
		ASSERT_TRUE(remote.open()) << "The simulated DCS reflector should bind to " << host;
		ASSERT_NO_FATAL_FAILURE(openPool(host)) << "The outgoing DCS pool should initialize on " << host;
		const CIPAddress ip(host);
		const CIPEndpoint peer(ip, remote.getPort());
		ASSERT_TRUE(CDCSHandler::link(&callback, repeater, gateway, peer))
			<< "The gateway should start a DCS link to " << gateway;
		unsigned char raw[520] = {};
		CIPEndpoint target;
		ASSERT_EQ(remote.read(raw, sizeof(raw), target), 519)
			<< "The initial DCS link request should contain 519 bytes.";
		ASSERT_EQ(target.getAddress(), ip) << "The request should use the selected loopback address.";
		CConnectData request;
		ASSERT_TRUE(request.setDCSData(raw, 519U, target, peer.getPort()))
			<< "The reflector should decode the initial DCS request.";
		EXPECT_EQ(request.getType(), CT_LINK1) << "The initial connection command should be LINK1.";
		EXPECT_EQ(request.getReflector(), gateway)
			<< "The request should retain the configured reflector callsign.";
		EXPECT_EQ(request.getRepeater(), repeater) << "The request should identify the originating repeater.";

		CConnectData response(repeater, reflector, reject ? CT_NAK : CT_ACK, target);
		auto size = response.getDCSData(raw, sizeof(raw));
		ASSERT_EQ(size, 14U) << "A DCS ACK or NAK should contain 14 bytes.";
		CConnectData wrong;
		ASSERT_TRUE(wrong.setDCSData(raw, size, peer, target.getPort() - 1U))
			<< "The test reply should decode with a different local port.";
		CDCSHandler::process(wrong);
		ASSERT_TRUE(wrong.setDCSData(raw, size, CIPEndpoint(ip, 1U), target.getPort()))
			<< "The test reply should decode with a different remote port.";
		CDCSHandler::process(wrong);
		EXPECT_TRUE(callback.linked.empty()) << "A reply on the wrong port must not establish a link.";
		EXPECT_EQ(callback.refused, 0U) << "A reply on the wrong port must not signal a refusal.";
		ASSERT_TRUE(remote.write(raw, size, target))
			<< "The reflector should send its response to the correct endpoint.";
		ASSERT_EQ(pool->read(), DC_CONNECT) << "The pool should recognize the connection response.";
		std::unique_ptr<CConnectData> reply(pool->readConnect());
		ASSERT_TRUE(reply) << "The DCS connection response should decode.";
		ASSERT_EQ(reply->getDestination(), peer) << "The response should identify the simulated reflector.";
		CDCSHandler::process(*reply);
		if (reject) {
			EXPECT_EQ(callback.refused, 1U) << "A matching NAK should report one refusal.";
			auto* next = pool->getHandler();
			ASSERT_NE(next, nullptr) << "The pool should be reusable after a NAK.";
			EXPECT_EQ(next->getPort(), target.getPort()) << "A refusal should free the original outgoing port.";
			pool->release(next);
			return;
		}
		EXPECT_EQ(callback.linked, gateway)
			<< "An ACK should report the original gateway callsign including any XLX prefix.";

		CPollData poll(reflector, repeater, DIR_INCOMING, target);
		size = poll.getDCSData(raw, sizeof(raw));
		ASSERT_EQ(size, 22U) << "The reflector poll should contain 22 bytes.";
		ASSERT_TRUE(remote.write(raw, size, target)) << "The reflector should send its poll to the gateway.";
		ASSERT_EQ(pool->read(), DC_POLL) << "The pool should recognize a 22-byte DCS poll.";
		std::unique_ptr<CPollData> incoming(pool->readPoll());
		ASSERT_TRUE(incoming) << "The incoming reflector poll should decode.";
		CDCSHandler::process(*incoming);
		CIPEndpoint sender;
		ASSERT_EQ(remote.read(raw, sizeof(raw), sender), 17)
			<< "The gateway should answer the 22-byte poll with 17 bytes.";
		ASSERT_EQ(sender, target) << "The poll reply should use the original link endpoint.";
		CPollData pong;
		ASSERT_TRUE(pong.setDCSData(raw, 17U, sender, peer.getPort()))
			<< "The reflector should decode the 17-byte reply.";
		EXPECT_EQ(pong.getData1(), repeater) << "The first reply field should identify the repeater.";
		EXPECT_EQ(pong.getData2(), reflector) << "The second reply field should identify the DCS module.";

		CAMBEData data;
		data.setId(42U);
		unsigned char payload[DV_FRAME_LENGTH_BYTES] = {0x42};
		data.setData(payload, sizeof(payload));
		data.getHeader().setRepeaters(repeater, reflector);
		for (unsigned int seq = 0U; seq < 2U; ++seq) {
			data.setSeq(seq);
			data.setEnd(seq == 1U);
			size = data.getDCSData(raw, sizeof(raw));
			ASSERT_TRUE(remote.write(raw, size, target)) << "The reflector should send voice sequence " << seq;
			ASSERT_EQ(pool->read(), DC_DATA) << "The pool should classify the packet as DCS voice data.";
			std::unique_ptr<CAMBEData> received(pool->readData());
			ASSERT_TRUE(received) << "The DCS voice frame should decode.";
			EXPECT_EQ(received->getDestination(), peer)
				<< "The voice frame should preserve the reflector endpoint.";
			EXPECT_EQ(received->getHeader().getDestination(), peer)
				<< "The embedded header should identify the same reflector.";
			EXPECT_EQ(received->getHeader().getMyPort(), target.getPort())
				<< "The embedded header should retain the gateway port.";
			EXPECT_EQ(received->isEnd(), seq == 1U) << "Only the second voice frame should carry the end flag.";
			CDCSHandler::process(*received);
		}
		EXPECT_EQ(callback.headers, 1U) << "The stream should deliver one original header excluding duplicates.";
		EXPECT_EQ(callback.audio, 2U) << "The callback should receive both voice frames.";

		CDCSHandler::writeHeader(&callback, data.getHeader(), DIR_OUTGOING);
		CDCSHandler::writeAMBE(&callback, data, DIR_OUTGOING);
		ASSERT_EQ(remote.read(raw, sizeof(raw), sender), 100)
			<< "An outgoing DCS voice frame should contain 100 bytes.";
		EXPECT_EQ(sender, target) << "Outgoing voice should use the established endpoint.";
		EXPECT_EQ(raw[46], 0x42) << "The first payload byte should remain 0x42 at offset 46.";
		CDCSHandler::unlink(&callback);
		ASSERT_EQ(remote.read(raw, sizeof(raw), sender), 19) << "A DCS unlink request should contain 19 bytes.";
		EXPECT_EQ(sender, target) << "Unlink should use the established endpoint.";
	}
};

TEST_F(DCSEndpoints, IPv4Link)
{
	checkLink("127.0.0.1", reflector);
}

TEST_F(DCSEndpoints, UnsupportedFamilyReleasesPort)
{
	ASSERT_NO_FATAL_FAILURE(openPool("127.0.0.1")) << "An IPv4-only pool should initialize on loopback.";
	ASSERT_FALSE(CDCSHandler::link(&callback, repeater, reflector, CIPEndpoint(CIPAddress("::1"), DCS_PORT)))
		<< "An IPv4-only pool should reject the IPv6 reflector.";
	EXPECT_TRUE(callback.linked.empty()) << "An unsupported family should not report an active link.";
	auto* next = pool->getHandler();
	ASSERT_NE(next, nullptr) << "The pool should remain usable after rejecting IPv6.";
	EXPECT_EQ(next->getPort(), localPort) << "The rejected request should release the first outgoing port.";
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
		ASSERT_GE(fd, 0) << "The OS should create an IPv6 UDP probe socket.";
		sockaddr_in6 addr{};
		addr.sin6_family = AF_INET6;
		addr.sin6_addr = in6addr_loopback;
		int result = ::bind(fd, reinterpret_cast<sockaddr*>(&addr), sizeof(addr));
		int error = errno;
		::close(fd);
		if (result < 0 && error == EADDRNOTAVAIL)
			GTEST_SKIP() << "IPv6 loopback unavailable";
		ASSERT_EQ(result, 0) << "The OS should bind the probe to ::1.";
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
	ASSERT_TRUE(remote.open()) << "The simulated XLX reflector should bind both loopback addresses.";
	ASSERT_TRUE(probe.open()) << "The probe should reserve a shared dual-stack port.";
	localPort = probe.getPort();
	ASSERT_GT(localPort, 1U) << "The selected port should leave room for the pool base.";
	probe.close();
	pool.reset(new CDCSProtocolHandlerPool(localPort - 1U, "127.0.0.1", "::1"));
	CDCSHandler::setDCSProtocolHandlerPool(pool.get());
	const CIPEndpoint peer(CIPAddress("127.0.0.1"), remote.getPort());
	ASSERT_TRUE(CDCSHandler::link(&callback, repeater, "XLX208 A", peer))
		<< "The initial XLX208 link should start over IPv4.";
	unsigned char raw[520] = {};
	CIPEndpoint sender;
	ASSERT_EQ(remote.read(raw, sizeof(raw), sender), 519) << "XLX208 should receive the 519-byte link request.";
	EXPECT_EQ(sender, CIPEndpoint(CIPAddress("127.0.0.1"), localPort))
		<< "The initial request should originate from the IPv4 pool port.";

	CDCSHandler::gatewayUpdate("XLX208 G", "::1");
	CDCSHandler::gatewayUpdate("XLX208 G", "invalid");
	CDCSHandler::unlink(&callback);
	ASSERT_EQ(remote.read(raw, sizeof(raw), sender), 19)
		<< "XLX208 should receive the 19-byte unlink after the address update.";
	EXPECT_EQ(sender, CIPEndpoint(CIPAddress("::1"), localPort))
		<< "The last valid IPv6 address should remain active on the original port.";
}

TEST_F(DCSIPv6, IncomingLinkToUnknownModule)
{
	CDCSProtocolHandler incoming(0U, "", "::1");
	ASSERT_TRUE(incoming.open()) << "The DCS listener should bind to ::1.";
	CDCSHandler::setDCSProtocolIncoming(&incoming);
	CDCSProtocolHandler remote(0U, "", "::1");
	ASSERT_TRUE(remote.open()) << "The remote DCS client should bind to ::1.";
	const CIPEndpoint target(CIPAddress("::1"), incoming.getPort());
	ASSERT_TRUE(remote.writeConnect(CConnectData(repeater, reflector, CT_LINK1, target)))
		<< "The client should request a link to an unknown module.";
	ASSERT_EQ(incoming.read(), DC_CONNECT) << "The incoming socket should recognize the link request.";
	std::unique_ptr<CConnectData> request(incoming.readConnect());
	ASSERT_TRUE(request) << "The unknown module request should decode successfully.";
	CDCSHandler::process(*request);
	ASSERT_EQ(remote.read(), DC_CONNECT) << "The remote client should receive a connection response.";
	std::unique_ptr<CConnectData> reply(remote.readConnect());
	ASSERT_TRUE(reply) << "The refusal packet should decode.";
	EXPECT_EQ(reply->getType(), CT_NAK) << "An unknown module should return a NAK.";
	EXPECT_EQ(reply->getDestination(), target) << "The NAK should come from the requested IPv6 endpoint.";
}
}

TEST_F(DCSIPv6, RetrySelectsFamilyAndKeepsPorts)
{
	CUDPReaderWriter remote("127.0.0.1", "::1", 0U);
	CUDPReaderWriter probe("127.0.0.1", "::1", 0U);
	ASSERT_TRUE(remote.open()) << "The reflector should listen on both families.";
	ASSERT_TRUE(probe.open()) << "The pool needs a free dual-stack port.";
	const auto port = probe.getPort();
	ASSERT_GT(port, 1U) << "The pool needs room for its base port.";
	localPort = probe.getPort();
	probe.close();
	pool.reset(new CDCSProtocolHandlerPool(port - 1U, "127.0.0.1", "::1"));
	CDCSHandler::setDCSProtocolHandlerPool(pool.get());
	const CIPEndpoint peer(CIPAddress("::1"), remote.getPort());
	ASSERT_TRUE(CDCSHandler::link(&callback, repeater, "XLX208 A", peer)) << "The initial XLX request should succeed.";
	ASSERT_EQ(localPort, port) << "The outgoing socket should use the reserved port.";
	unsigned char raw[520] = {};
	CIPEndpoint sender;
	ASSERT_EQ(remote.read(raw, sizeof(raw), sender), 519) << "The initial link request should reach the reflector.";
	EXPECT_EQ(sender, CIPEndpoint(CIPAddress("::1"), port)) << "The initial request should use IPv6.";

	CConnectData ack(repeater, reflector, CT_ACK, sender);
	const auto size = ack.getDCSData(raw, sizeof(raw));
	CConnectData reply;
	ASSERT_TRUE(reply.setDCSData(raw, size, peer, port)) << "The initial ACK should decode.";
	CDCSHandler::process(reply);
	ASSERT_EQ(callback.linked, "XLX208 A") << "The link must be established before simulating inactivity.";

	callback.retryAddress = CIPAddress("127.0.0.1");
	CDCSHandler::clock(61000U);
	ASSERT_EQ(remote.read(raw, sizeof(raw), sender), 519) << "Inactivity should trigger a new link request.";
	EXPECT_EQ(sender, CIPEndpoint(callback.retryAddress, port)) << "IPv4 fallback must preserve the pool port.";

	callback.retryAddress = CIPAddress();
	for (unsigned int attempt = 0U; attempt < 2U; ++attempt) {
		CDCSHandler::clock(2100U);
		EXPECT_EQ(remote.read(raw, sizeof(raw), sender), 0) << "No route should suppress this retry.";
	}
	callback.retryAddress = CIPAddress("::1");
	CDCSHandler::clock(10000U);
	ASSERT_EQ(remote.read(raw, sizeof(raw), sender), 519) << "Retries should resume when a route returns.";
	EXPECT_EQ(sender, CIPEndpoint(callback.retryAddress, port)) << "The retry should use IPv6 again on the same port.";
}
