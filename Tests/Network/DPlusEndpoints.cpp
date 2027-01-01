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
	unsigned int links = 0U, headers = 0U, audio = 0U, refused = 0U;
	bool process(CHeaderData&, DIRECTION, AUDIO_SOURCE) override { ++headers; return true; }
	bool process(CAMBEData&, DIRECTION, AUDIO_SOURCE) override { ++audio; return true; }
	void linkUp(DSTAR_PROTOCOL, const std::string&) override { ++links; }
	void linkRefused(DSTAR_PROTOCOL, const std::string&) override { ++refused; }
	CIPAddress retryAddress;
	CIPAddress getReconnectAddress(DSTAR_PROTOCOL protocol, const CIPAddress&) const override
	{
		EXPECT_EQ(protocol, DP_DPLUS) << "Reconnection must keep the original protocol.";
		return retryAddress;
	}
	bool linkFailed(DSTAR_PROTOCOL, const std::string&, bool recoverable) override { return recoverable; }
};

class DPlusEndpoints : public ::testing::Test {
protected:
	CCacheManager cache;
	std::unique_ptr<CDPlusProtocolHandlerPool> pool;

	void SetUp() override
	{
		CDPlusHandler::initialise(4U, cache);
		CDPlusHandler::setCallsign("F5ZEE  G");
		CDPlusHandler::setMaxDongles(3U);
		CDPlusHandler::setDPlusLogin("F4FXL");
	}

	void TearDown() override
	{
		CDPlusHandler::finalise();
	}

	void checkLink(const std::string& host, bool busy = false, bool testUpdates = false)
	{
		CUDPReaderWriter remote(host, 0), probe(host, 0);
		ASSERT_TRUE(remote.open()) << "The simulated reflector should bind to " << host;
		ASSERT_TRUE(probe.open()) << "The port probe should open on " << host;
		const unsigned int port = probe.getPort();
		ASSERT_GT(port, 1U) << "The probe should leave room for a valid pool base port.";
		probe.close();
		const CIPAddress ip(host);
		const CIPEndpoint peer(ip, remote.getPort());
		pool.reset(new CDPlusProtocolHandlerPool(port - 1U, (testUpdates || ip.isIPv4()) ? "127.0.0.1" : "", (testUpdates || ip.isIPv6()) ? "::1" : ""));
		CDPlusHandler::setDPlusProtocolHandlerPool(pool.get());
		Callback callback;
		unsigned int local = 0U;
		CDPlusHandler::link(&callback, "F5ZEE  B", "REF999 A", peer, local);
		ASSERT_EQ(local, port) << "The outgoing handler should use the first port above the pool base.";
		const CIPEndpoint target(ip, local);
		unsigned char raw[100] = {};
		CIPEndpoint sender;
		ASSERT_EQ(remote.read(raw, sizeof(raw), sender), 5) << "DPlus should start with a five-byte LINK1 request.";
		ASSERT_EQ(sender, target) << "LINK1 should originate from the outgoing DPlus socket.";
		ASSERT_EQ(raw[4], 1U) << "The LINK1 command byte should be 1.";

		// The reflector echoes LINK1 and receives the gateway login (LINK2).
		ASSERT_TRUE(remote.write(raw, 5U, target)) << "The reflector should echo the LINK1 challenge.";
		ASSERT_EQ(pool->read(), DP_CONNECT) << "The echo should be a connection packet.";
		std::unique_ptr<CConnectData> challenge(pool->readConnect());
		ASSERT_TRUE(challenge) << "The LINK1 challenge should decode.";
		ASSERT_EQ(challenge->getType(), CT_LINK1) << "The echo should retain the LINK1 command.";
		CDPlusHandler::process(*challenge);
		EXPECT_EQ(callback.links, 0U) << "A LINK1 echo alone must not establish a link.";
		ASSERT_EQ(remote.read(raw, sizeof(raw), sender), 28) << "The LINK2 login should contain 28 bytes.";
		EXPECT_EQ(sender, target) << "LINK2 should use the same local endpoint as LINK1.";
		EXPECT_EQ(std::string(reinterpret_cast<char*>(raw + 4), 5), "F4FXL")
			<< "The login field at offset four should start with F4FXL.";

		CConnectData ack(busy ? CT_NAK : CT_ACK, target);
		auto size = ack.getDPlusData(raw, sizeof(raw));
		CConnectData wrong;
		ASSERT_TRUE(wrong.setDPlusData(raw, size, peer, local - 1U))
			<< "The decoder should accept a reply tagged with a different local port.";
		CDPlusHandler::process(wrong);
		ASSERT_TRUE(wrong.setDPlusData(raw, size, CIPEndpoint(ip, peer.getPort() == 1U ? 2U : 1U), local))
			<< "The decoder should accept a reply tagged with a different remote port.";
		CDPlusHandler::process(wrong);
		EXPECT_EQ(callback.links, 0U) << "An ACK on either wrong port must not establish a link.";

		ASSERT_TRUE(remote.write(raw, size, target)) << "The reflector should send its login response.";
		ASSERT_EQ(pool->read(), DP_CONNECT)
			<< "The pool should recognize the login response as a connection packet.";
		std::unique_ptr<CConnectData> reply(pool->readConnect());
		ASSERT_TRUE(reply) << "The DPlus login response should decode.";
		EXPECT_EQ(reply->getDestination(), peer) << "The login response should identify the simulated reflector.";
		CDPlusHandler::process(*reply);
		if (busy) {
			EXPECT_EQ(callback.links, 0U) << "BUSY must not establish a DPlus link.";
			EXPECT_EQ(callback.refused, 1U) << "BUSY should notify the callback of one refusal.";
			ASSERT_EQ(remote.read(raw, sizeof(raw), sender), 5)
				<< "A refused login should trigger a five-byte disconnect.";
			EXPECT_EQ(sender, target) << "The disconnect should originate from the rejected session.";
			EXPECT_EQ(raw[4], 0U) << "The BUSY response should trigger an UNLINK command.";
			auto* next = pool->getHandler();
			ASSERT_NE(next, nullptr) << "The pool should allocate a handler after BUSY.";
			EXPECT_EQ(next->getPort(), local) << "A refused login should free the original port.";
			pool->release(next);
			return;
		}
		ASSERT_EQ(callback.links, 1U) << "OKRW should establish exactly one DPlus link.";

		CHeaderData header;
		header.setId(42U);
		header.setRepeaters("F5ZEE  B", "REF999 A");
		size = header.getDPlusData(raw, sizeof(raw), true);
		if (testUpdates) {
			const std::string gateway = "REF999 G";
			const CIPAddress other(ip.isIPv4() ? "::1" : "127.0.0.1");
			const CIPAddress moved(ip.isIPv4() ? "192.0.2.42" : "2001:db8::42");
			auto announce = [&](const CIPAddress& address) {
				cache.updateGateway(gateway, CIPAddresses(address.toString()), DP_DEXTRA, false, false);
				CDPlusHandler::gatewayUpdate(gateway);
			};
			auto receive = [&](const CIPAddress& address) {
				CHeaderData packet;
				ASSERT_TRUE(packet.setDPlusData(raw, size, true, CIPEndpoint(address, peer.getPort()), local));
				CDPlusHandler::process(packet);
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
		ASSERT_EQ(pool->read(), DP_HEADER) << "The pool should classify the packet as a header.";
		std::unique_ptr<CHeaderData> received(pool->readHeader());
		ASSERT_TRUE(received) << "The voice header should decode successfully.";
		EXPECT_EQ(received->getDestination(), peer) << "The header should retain the reflector endpoint.";
		CDPlusHandler::process(*received);
		EXPECT_EQ(callback.headers, 1U) << "The callback should receive the voice header once.";

		CAMBEData data;
		data.setId(42U);
		data.setSeq(1U);
		unsigned char payload[DV_FRAME_LENGTH_BYTES] = {};
		data.setData(payload, sizeof(payload));
		size = data.getDPlusData(raw, sizeof(raw));
		ASSERT_TRUE(remote.write(raw, size, target)) << "The reflector should send an AMBE frame.";
		ASSERT_EQ(pool->read(), DP_AMBE) << "The pool should classify the packet as AMBE.";
		std::unique_ptr<CAMBEData> audio(pool->readAMBE());
		ASSERT_TRUE(audio) << "The voice frame should decode successfully.";
		EXPECT_EQ(audio->getDestination(), peer) << "The AMBE frame should retain the reflector endpoint.";
		CDPlusHandler::process(*audio);
		EXPECT_EQ(callback.audio, 1U) << "The callback should receive one voice frame.";

		data.setEnd(true);
		size = data.getDPlusData(raw, sizeof(raw));
		ASSERT_EQ(size, 32U) << "The final DPlus frame should contain 32 bytes.";
		ASSERT_TRUE(remote.write(raw, size, target)) << "The reflector should send the end frame.";
		ASSERT_EQ(pool->read(), DP_AMBE) << "The pool should classify the end frame as AMBE.";
		audio.reset(pool->readAMBE());
		ASSERT_TRUE(audio) << "The final AMBE frame should decode.";
		EXPECT_TRUE(audio->isEnd()) << "The decoded frame should preserve the end flag.";
		CDPlusHandler::process(*audio);
		EXPECT_EQ(callback.audio, 2U) << "The callback should receive both the voice and end frames.";

		CDPlusHandler::unlink(&callback);
		ASSERT_EQ(remote.read(raw, sizeof(raw), sender), 5)
			<< "The first disconnect packet should contain five bytes.";
		EXPECT_EQ(sender, target) << "The first disconnect should use the established endpoint.";
		EXPECT_EQ(raw[4], 0U) << "The first disconnect should carry command zero.";
		// Local unlink sends twice and releases the socket immediately.
		ASSERT_EQ(remote.read(raw, sizeof(raw), sender), 5)
			<< "The second disconnect packet should contain five bytes.";
		EXPECT_EQ(sender, target) << "The second disconnect should use the same endpoint.";
		EXPECT_EQ(raw[4], 0U) << "The repeated disconnect should also carry command zero.";
		auto* next = pool->getHandler();
		ASSERT_NE(next, nullptr) << "The pool should allocate a new handler immediately after unlink.";
		EXPECT_EQ(next->getPort(), local) << "Local unlink should release the original port.";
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

TEST_F(DPlusIPv6, GatewayUpdateKeepsIPv4Link)
{
	checkLink("127.0.0.1", false, true);
}

TEST_F(DPlusIPv6, GatewayUpdateKeepsIPv6Link)
{
	checkLink("::1", false, true);
}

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
	ASSERT_TRUE(incoming.open()) << "The listener should bind both loopback families.";
	CDPlusHandler::setDPlusProtocolIncoming(&incoming);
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

		for (auto type : {CT_LINK1, CT_LINK2}) {
			CConnectData request("F4FXL  B", type, target);
			const auto size = request.getDPlusData(raw, sizeof(raw));
			ASSERT_TRUE(remote.write(raw, size, target))
				<< "The dongle should send the handshake packet over " << host;
			ASSERT_EQ(incoming.read(), DP_CONNECT) << "DPlus should classify the handshake as a connection packet.";
			std::unique_ptr<CConnectData> message(incoming.readConnect());
			ASSERT_TRUE(message) << "The dongle handshake should decode.";
			ASSERT_EQ(message->getDestination(), peer) << "The request should identify the dongle endpoint.";
			EXPECT_EQ(message->getType(), type) << "The decoder should preserve the handshake phase.";
			CDPlusHandler::process(*message);
			const int length = remote.read(raw, sizeof(raw), sender);
			ASSERT_EQ(length, type == CT_LINK1 ? 5 : 8)
				<< "LINK1 should receive five bytes and LINK2 should receive eight.";
			EXPECT_EQ(sender, target) << "Both replies should originate from the DPlus listener.";
			CConnectData reply;
			ASSERT_TRUE(reply.setDPlusData(raw, length, sender, remote.getPort()))
				<< "The handshake reply should decode successfully.";
			EXPECT_EQ(reply.getType(), type == CT_LINK1 ? CT_LINK1 : CT_ACK)
				<< "The listener should echo LINK1 and acknowledge LINK2.";
		}
		CPollData request(target);
		const auto size = request.getDPlusData(raw, sizeof(raw));
		ASSERT_TRUE(remote.write(raw, size, target)) << "The dongle should send a keepalive over " << host;
		ASSERT_EQ(incoming.read(), DP_POLL) << "DPlus should classify the keepalive as a poll.";
		std::unique_ptr<CPollData> poll(incoming.readPoll());
		ASSERT_TRUE(poll) << "The keepalive should decode successfully.";
		EXPECT_EQ(poll->getDestination(), peer) << "The poll should identify the dongle on " << host;
		CDPlusHandler::process(*poll);
	}
	EXPECT_EQ(CDPlusHandler::getDongles(), "P:F4FXL  B  P:F4FXL  B  ")
		<< "IPv4 and IPv6 logins with the same callsign should create separate entries.";
}

TEST_F(DPlusEndpoints, IgnoreTruncatedFrames)
{
	CDPlusProtocolHandler incoming(0U, "127.0.0.1");
	ASSERT_TRUE(incoming.open()) << "The DPlus listener should open on IPv4 loopback.";
	CUDPReaderWriter remote("127.0.0.1", 0U);
	ASSERT_TRUE(remote.open()) << "The sender should bind to IPv4 loopback.";
	const CIPEndpoint target(CIPAddress("127.0.0.1"), incoming.getPort());
	unsigned char raw[60] = {};
	CHeaderData header;
	ASSERT_EQ(header.getDPlusData(raw, sizeof(raw), true), 58U)
		<< "A complete DPlus header should contain 58 bytes.";
	for (auto length : {1U, 5U, 28U, 29U, 57U})
		ASSERT_TRUE(remote.write(raw, length, target))
			<< "The sender should transmit a truncated header of length " << length;
	CPollData request(target);
	const auto size = request.getDPlusData(raw, sizeof(raw));
	ASSERT_TRUE(remote.write(raw, size, target)) << "A valid poll should follow the truncated headers.";
	EXPECT_EQ(incoming.read(), DP_POLL)
		<< "The reader should discard all truncated headers and return the valid poll.";
}

TEST_F(DPlusEndpoints, UnsupportedFamilyDoesNotReservePort)
{
	pool.reset(new CDPlusProtocolHandlerPool(DPLUS_PORT, "127.0.0.1"));
	CDPlusHandler::setDPlusProtocolHandlerPool(pool.get());
	Callback callback;
	unsigned int port = 1U;
	CDPlusHandler::link(&callback, "F5ZEE  B", "REF999 A", CIPEndpoint(CIPAddress("::1"), DPLUS_PORT), port);
	EXPECT_EQ(port, 0U) << "An IPv4-only pool should refuse an IPv6 peer and report port zero.";
	auto* handler = pool->getHandler();
	ASSERT_NE(handler, nullptr) << "The pool should remain usable after rejecting IPv6.";
	EXPECT_EQ(handler->getPort(), DPLUS_PORT + 1U)
		<< "A rejected link should leave the first outgoing port available.";
	pool->release(handler);
}
}

TEST_F(DPlusIPv6, RetrySelectsFamilyAndKeepsPorts)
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
	pool.reset(new CDPlusProtocolHandlerPool(port - 1U, "127.0.0.1", "::1"));
	CDPlusHandler::setDPlusProtocolHandlerPool(pool.get());
	const CIPEndpoint peer(CIPAddress("::1"), remote.getPort());
	CDPlusHandler::link(&callback, "F5ZEE  B", "REF999 A", peer, localPort);
	ASSERT_EQ(localPort, port) << "The outgoing socket should use the reserved port.";
	unsigned char raw[520] = {};
	CIPEndpoint sender;
	ASSERT_EQ(remote.read(raw, sizeof(raw), sender), 5) << "The initial link request should reach the reflector.";
	EXPECT_EQ(sender, CIPEndpoint(CIPAddress("::1"), port)) << "The initial request should use IPv6.";

	CConnectData ack(CT_ACK, sender);
	const auto size = ack.getDPlusData(raw, sizeof(raw));
	CConnectData reply;
	ASSERT_TRUE(reply.setDPlusData(raw, size, peer, port)) << "The initial ACK should decode.";
	CDPlusHandler::process(reply);
	ASSERT_EQ(callback.links, 1U) << "The link must be established before simulating inactivity.";

	callback.retryAddress = CIPAddress("127.0.0.1");
	CDPlusHandler::clock(61000U);
	ASSERT_EQ(remote.read(raw, sizeof(raw), sender), 5) << "Inactivity should trigger a new link request.";
	EXPECT_EQ(sender, CIPEndpoint(callback.retryAddress, port)) << "IPv4 fallback must preserve the pool port.";

	callback.retryAddress = CIPAddress();
	for (unsigned int attempt = 0U; attempt < 2U; ++attempt) {
		CDPlusHandler::clock(2100U);
		EXPECT_EQ(remote.read(raw, sizeof(raw), sender), 0) << "No route should suppress this retry.";
	}
	callback.retryAddress = CIPAddress("::1");
	CDPlusHandler::clock(10000U);
	ASSERT_EQ(remote.read(raw, sizeof(raw), sender), 5) << "Retries should resume when a route returns.";
	EXPECT_EQ(sender, CIPEndpoint(callback.retryAddress, port)) << "The retry should use IPv6 again on the same port.";
}
