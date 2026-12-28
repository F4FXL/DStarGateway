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
#include "CacheManager.h"
#include <gtest/gtest.h>
#include <memory>
#include <cerrno>
#include <netinet/in.h>
#include <sys/socket.h>
#include <unistd.h>

namespace {
class Callback : public IReflectorCallback {
public:
	unsigned int links = 0U, headers = 0U, audio = 0U;
	bool process(CHeaderData&, DIRECTION, AUDIO_SOURCE) override { ++headers; return true; }
	bool process(CAMBEData&, DIRECTION, AUDIO_SOURCE) override { ++audio; return true; }
	void linkUp(DSTAR_PROTOCOL, const std::string&) override { ++links; }
	void linkRefused(DSTAR_PROTOCOL, const std::string&) override {}
	CIPAddress retryAddress;
	CIPAddress getReconnectAddress(DSTAR_PROTOCOL protocol, const CIPAddress&) const override
	{
		EXPECT_EQ(protocol, DP_DEXTRA) << "Reconnection must keep the original protocol.";
		return retryAddress;
	}
	bool linkFailed(DSTAR_PROTOCOL, const std::string&, bool recoverable) override { return recoverable; }
};

class DExtraEndpoints : public ::testing::Test {
protected:
	CCacheManager cache;
	std::unique_ptr<CDExtraProtocolHandlerPool> pool;

	void SetUp() override
	{
		CDExtraHandler::initialise(4U, cache);
		CDExtraHandler::setCallsign("F5ZEE  G");
		CDExtraHandler::setMaxDongles(3U);
	}

	void TearDown() override
	{
		CDExtraHandler::finalise();
	}

	void checkLink(const std::string& host, bool testUpdates = false)
	{
		CUDPReaderWriter remote(host, 0), probe(host, 0);
		ASSERT_TRUE(remote.open()) << "The simulated reflector should bind to " << host;
		ASSERT_TRUE(probe.open()) << "The port probe should open on " << host;
		const unsigned int port = probe.getPort();
		ASSERT_GT(port, 1U) << "The probe should leave room for a valid pool base port.";
		probe.close();
		const CIPAddress ip(host);
		const CIPEndpoint peer(ip, remote.getPort());
		pool.reset(new CDExtraProtocolHandlerPool(port - 1U, (testUpdates || ip.isIPv4()) ? "127.0.0.1" : "", (testUpdates || ip.isIPv6()) ? "::1" : ""));
		CDExtraHandler::setDExtraProtocolHandlerPool(pool.get());
		Callback callback;
		unsigned int local = 0U;
		CDExtraHandler::link(&callback, "F5ZEE  B", "XRF999 A", peer, local);
		ASSERT_EQ(local, port) << "The outgoing handler should use the first port above the pool base.";
		const CIPEndpoint target(ip, local);
		unsigned char raw[100] = {};
		CIPEndpoint sender;
		ASSERT_EQ(remote.read(raw, sizeof(raw), sender), 11)
			<< "The initial DExtra link request should contain 11 bytes.";
		EXPECT_EQ(sender, target) << "The request should originate from the outgoing DExtra socket.";

		CConnectData ack("F5ZEE  B", "XRF999 A", CT_ACK, target);
		auto size = ack.getDExtraData(raw, sizeof(raw));
		CConnectData wrong;
		ASSERT_TRUE(wrong.setDExtraData(raw, size, peer, local - 1U))
			<< "The decoder should accept a reply tagged with a different local port.";
		CDExtraHandler::process(wrong);
		ASSERT_TRUE(wrong.setDExtraData(raw, size, CIPEndpoint(ip, peer.getPort() == 1U ? 2U : 1U), local))
			<< "The decoder should accept a reply tagged with a different remote port.";
		CDExtraHandler::process(wrong);
		EXPECT_EQ(callback.links, 0U) << "An ACK on either wrong port must not establish a link.";

		ASSERT_TRUE(remote.write(raw, size, target)) << "The reflector should return the valid ACK.";
		ASSERT_EQ(pool->read(), DE_CONNECT) << "The pool should classify the ACK as a connection packet.";
		std::unique_ptr<CConnectData> reply(pool->readConnect());
		ASSERT_TRUE(reply) << "The DExtra ACK should decode successfully.";
		EXPECT_EQ(reply->getDestination(), peer) << "The ACK should identify the simulated reflector.";
		CDExtraHandler::process(*reply);
		ASSERT_EQ(callback.links, 1U) << "A matching ACK should establish exactly one DExtra link.";

		CHeaderData header;
		header.setId(42U);
		header.setRepeaters("F5ZEE  B", "XRF999 A");
		size = header.getDExtraData(raw, sizeof(raw), true);
		if (testUpdates) {
			const std::string gateway = "XRF999 G";
			const CIPAddress other(ip.isIPv4() ? "::1" : "127.0.0.1");
			const CIPAddress moved(ip.isIPv4() ? "192.0.2.42" : "2001:db8::42");
			auto announce = [&](const CIPAddress& address) {
				cache.updateGateway(gateway, CIPAddresses(address.toString()), DP_DEXTRA, false, false);
				CDExtraHandler::gatewayUpdate(gateway);
			};
			auto receive = [&](const CIPAddress& address) {
				CHeaderData packet;
				ASSERT_TRUE(packet.setDExtraData(raw, size, true, CIPEndpoint(address, peer.getPort()), local));
				CDExtraHandler::process(packet);
			};

			announce(other);
			receive(other);
			ASSERT_EQ(callback.headers, 0U) << "The other family must not take over a dual-stack link.";
			announce(moved);
			announce(other);
			receive(ip);
			receive(other);
			ASSERT_EQ(callback.headers, 0U) << "Only the new address in the original family may send.";
			receive(moved);
			EXPECT_EQ(callback.headers, 1U) << "A same-family update must preserve the UDP port.";
			return;
		}

		ASSERT_TRUE(remote.write(raw, size, target)) << "The reflector should send the voice header.";
		ASSERT_EQ(pool->read(), DE_HEADER) << "The pool should classify the packet as a header.";
		std::unique_ptr<CHeaderData> received(pool->readHeader());
		ASSERT_TRUE(received) << "The voice header should decode successfully.";
		EXPECT_EQ(received->getDestination(), peer) << "The header should retain the reflector endpoint.";
		CDExtraHandler::process(*received);
		EXPECT_EQ(callback.headers, 1U) << "The callback should receive the voice header once.";

		CAMBEData data;
		data.setId(42U);
		data.setSeq(1U);
		unsigned char payload[DV_FRAME_LENGTH_BYTES] = {};
		data.setData(payload, sizeof(payload));
		size = data.getDExtraData(raw, sizeof(raw));
		ASSERT_TRUE(remote.write(raw, size, target)) << "The reflector should send an AMBE frame.";
		ASSERT_EQ(pool->read(), DE_AMBE) << "The pool should classify the packet as AMBE.";
		std::unique_ptr<CAMBEData> audio(pool->readAMBE());
		ASSERT_TRUE(audio) << "The voice frame should decode successfully.";
		EXPECT_EQ(audio->getDestination(), peer) << "The AMBE frame should retain the reflector endpoint.";
		CDExtraHandler::process(*audio);
		EXPECT_EQ(callback.audio, 1U) << "The callback should receive one voice frame.";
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

TEST_F(DExtraIPv6, GatewayUpdateKeepsIPv4Link)
{
	checkLink("127.0.0.1", true);
}

TEST_F(DExtraIPv6, GatewayUpdateKeepsIPv6Link)
{
	checkLink("::1", true);
}

TEST_F(DExtraIPv6, IPv6Link)
{
	checkLink("::1");
}

TEST_F(DExtraIPv6, DualStackDonglesAndNat)
{
	CDExtraProtocolHandler incoming(0U, "127.0.0.1", "::1");
	ASSERT_TRUE(incoming.open()) << "The listener should bind both loopback families.";
	CDExtraHandler::setDExtraProtocolIncoming(&incoming);
	CUDPReaderWriter remote("127.0.0.1", "::1", 0U);
	ASSERT_TRUE(remote.open()) << "The simulated dongle should open both families on one port.";
	for (const char* host : {"127.0.0.1", "::1"}) {
		const CIPEndpoint target(CIPAddress(host), incoming.getPort());
		const CIPEndpoint peer(CIPAddress(host), remote.getPort());
		unsigned char raw[32] = {};
		CIPEndpoint sender;
		incoming.traverseNat(host, peer.getPort());
		ASSERT_EQ(remote.read(raw, sizeof(raw), sender), 1) << "A NAT probe should contain exactly one byte.";
		EXPECT_EQ(sender, target) << "The NAT probe should originate from the listening endpoint on " << host;
		EXPECT_EQ(raw[0], 0U) << "The NAT probe payload should be zero.";

		const unsigned char request[] = "F4FXL   \x01";
		ASSERT_TRUE(remote.write(request, 9U, target)) << "The dongle should send its nine-byte poll over " << host;
		ASSERT_EQ(incoming.read(), DE_POLL) << "DExtra should recognize the dongle poll on " << host;
		std::unique_ptr<CPollData> poll(incoming.readPoll());
		ASSERT_TRUE(poll) << "The dongle poll should decode successfully.";
		EXPECT_EQ(poll->getDestination(), peer) << "The decoded poll should identify the dongle on " << host;
		CDExtraHandler::process(*poll);
		ASSERT_EQ(remote.read(raw, sizeof(raw), sender), 9)
			<< "A new dongle should receive a nine-byte poll reply.";
		EXPECT_EQ(sender, target) << "The reply should originate from the DExtra listener.";
		CDExtraHandler::process(*poll);
		EXPECT_EQ(remote.read(raw, sizeof(raw), sender), 0)
			<< "A repeated poll should refresh the link without a second welcome reply.";
	}
	EXPECT_EQ(CDExtraHandler::getDongles(), "X:F4FXL     X:F4FXL     ")
		<< "IPv4 and IPv6 dongles with the same callsign should have separate entries.";
}

TEST_F(DExtraEndpoints, UnsupportedFamilyDoesNotReservePort)
{
	pool.reset(new CDExtraProtocolHandlerPool(DEXTRA_PORT, "127.0.0.1"));
	CDExtraHandler::setDExtraProtocolHandlerPool(pool.get());
	Callback callback;
	unsigned int port = 1U;
	CDExtraHandler::link(&callback, "F5ZEE  B", "XRF999 A", CIPEndpoint(CIPAddress("::1"), DEXTRA_PORT), port);
	EXPECT_EQ(port, 0U) << "An IPv4-only pool should refuse an IPv6 peer and report port zero.";
	auto* handler = pool->getHandler();
	ASSERT_NE(handler, nullptr) << "The pool should remain usable after rejecting IPv6.";
	EXPECT_EQ(handler->getPort(), DEXTRA_PORT + 1U)
		<< "A rejected link should leave the first outgoing port available.";
	pool->release(handler);
}
}

TEST_F(DExtraIPv6, RetrySelectsFamilyAndKeepsPorts)
{
	CUDPReaderWriter remote("127.0.0.1", "::1", 0U);
	CUDPReaderWriter probe("127.0.0.1", "::1", 0U);
	ASSERT_TRUE(remote.open()) << "The reflector should listen on both families.";
	ASSERT_TRUE(probe.open()) << "The pool needs a free dual-stack port.";
	const auto port = probe.getPort();
	ASSERT_GT(port, 1U) << "The pool needs room for its base port.";
	unsigned int localPort = 0U;
	Callback callback;
	probe.close();
	pool.reset(new CDExtraProtocolHandlerPool(port - 1U, "127.0.0.1", "::1"));
	CDExtraHandler::setDExtraProtocolHandlerPool(pool.get());
	const CIPEndpoint peer(CIPAddress("::1"), remote.getPort());
	CDExtraHandler::link(&callback, "F5ZEE  B", "XRF999 A", peer, localPort);
	ASSERT_EQ(localPort, port) << "The outgoing socket should use the reserved port.";
	unsigned char raw[520] = {};
	CIPEndpoint sender;
	// DExtra sends two copies of every link request.
	auto expectRequest = [&](const CIPAddress& address) {
		for (unsigned int copy = 0U; copy < 2U; ++copy) {
			ASSERT_EQ(remote.read(raw, sizeof(raw), sender), 11) << "Both DExtra requests should reach the reflector.";
			EXPECT_EQ(sender, CIPEndpoint(address, port)) << "Both copies must use the selected family and original port.";
		}
	};
	ASSERT_NO_FATAL_FAILURE(expectRequest(CIPAddress("::1")));

	CConnectData ack("F5ZEE  B", "XRF999 A", CT_ACK, sender);
	const auto size = ack.getDExtraData(raw, sizeof(raw));
	CConnectData reply;
	ASSERT_TRUE(reply.setDExtraData(raw, size, peer, port)) << "The initial ACK should decode.";
	CDExtraHandler::process(reply);
	ASSERT_EQ(callback.links, 1U) << "The link must be established before simulating inactivity.";

	callback.retryAddress = CIPAddress("127.0.0.1");
	CDExtraHandler::clock(61000U);
	ASSERT_NO_FATAL_FAILURE(expectRequest(callback.retryAddress));

	callback.retryAddress = CIPAddress();
	for (unsigned int attempt = 0U; attempt < 2U; ++attempt) {
		CDExtraHandler::clock(2100U);
		EXPECT_EQ(remote.read(raw, sizeof(raw), sender), 0) << "No route should suppress this retry.";
	}
	callback.retryAddress = CIPAddress("::1");
	CDExtraHandler::clock(10000U);
	ASSERT_NO_FATAL_FAILURE(expectRequest(callback.retryAddress));
}
