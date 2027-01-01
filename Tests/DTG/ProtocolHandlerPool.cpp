/*
 *   Copyright (c) 2026 by Geoffrey Merck F4FXL / KC3FRA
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

#include "DTGProtocolHandlerPool.h"
#include <gtest/gtest.h>
#include <string>

namespace {
const CIPAddress loopback("127.0.0.1");
const std::string module = "F5ZEE  C";
using ReadResult = CDTGProtocolHandler::ReadResult;

TEST(DTGProtocolHandlerPool, IndependentPortsAndRelease)
{
	CUDPReaderWriter server("127.0.0.1", 0U);
	ASSERT_TRUE(server.open());
	CDTGProtocolHandlerPool pool("127.0.0.1", "", IPS_IPV4);
	auto* first = pool.getHandler(module, {loopback}, server.getPort());
	auto* second = pool.getHandler("F5ZEE  B", {loopback}, server.getPort());
	ASSERT_NE(nullptr, first);
	ASSERT_NE(nullptr, second);

	CDTGPacket poll;
	unsigned char buffer[32U];
	CIPEndpoint a, b;
	ASSERT_TRUE(poll.setControl(module, DTG_POLL));
	ASSERT_TRUE(first->write(poll));
	ASSERT_EQ(12, server.read(buffer, sizeof(buffer), a));
	ASSERT_TRUE(poll.setControl("F5ZEE  B", DTG_POLL));
	ASSERT_TRUE(second->write(poll));
	ASSERT_EQ(12, server.read(buffer, sizeof(buffer), b));
	EXPECT_NE(a.getPort(), b.getPort()) << "Modules sharing a server need distinct UDP ports.";

	pool.release(first);
	CUDPReaderWriter probe("127.0.0.1", a.getPort());
	EXPECT_TRUE(probe.open()) << "Release must free the ephemeral UDP port.";
	probe.close();

	ASSERT_TRUE(server.write(buffer, 12U, b));
	CDTGPacket reply;
	ASSERT_EQ(ReadResult::Packet, second->read(reply)) << "Releasing one module must leave the other session intact.";
	EXPECT_EQ(DTG_POLL, reply.getType());
	pool.release(second);
}

TEST(DTGProtocolHandlerPool, IgnoreForeignAndMalformedPackets)
{
	CUDPReaderWriter server("127.0.0.1", 0U), other("127.0.0.1", 0U);
	ASSERT_TRUE(server.open());
	ASSERT_TRUE(other.open());
	CDTGProtocolHandlerPool pool("127.0.0.1", "", IPS_IPV4);
	auto* handler = pool.getHandler(module, {loopback}, server.getPort());
	ASSERT_NE(nullptr, handler);
	CDTGPacket poll, reply;
	ASSERT_TRUE(poll.setControl(module, DTG_POLL));
	ASSERT_TRUE(handler->write(poll));
	unsigned char buffer[32U];
	CIPEndpoint peer;
	ASSERT_EQ(12, server.read(buffer, sizeof(buffer), peer));
	ASSERT_TRUE(other.write(buffer, 12U, peer));
	EXPECT_EQ(ReadResult::Ignored, handler->read(reply)) << "Reject a valid packet from a different UDP port.";
	ASSERT_TRUE(server.write(buffer, 11U, peer));
	buffer[11U] = 'B';
	ASSERT_TRUE(server.write(buffer, 12U, peer));
	ASSERT_TRUE(server.write(poll.getData(), poll.getLength(), peer));
	EXPECT_EQ(ReadResult::Ignored, handler->read(reply)) << "Reject a truncated packet.";
	EXPECT_EQ(ReadResult::Ignored, handler->read(reply)) << "Reject a different module on the same server.";
	ASSERT_EQ(ReadResult::Packet, handler->read(reply)) << "Keep the valid packet immediately behind the rejected ones.";
	EXPECT_EQ(DTG_POLL, reply.getType());
	EXPECT_EQ(ReadResult::Idle, handler->read(reply)) << "An empty socket ends the receive loop.";
}

TEST(DTGProtocolHandlerPool, RetryWithUsableAddress)
{
	CDTGProtocolHandlerPool pool("127.0.0.1", "", IPS_DUAL_PREFER_IPV6);
	EXPECT_EQ(nullptr, pool.getHandler(module, {CIPAddress("::1")}, 30071U)) << "An IPv4 socket cannot reach an IPv6-only server.";
	auto* handler = pool.getHandler(module, {CIPAddress("::1"), loopback}, 30071U);
	ASSERT_NE(nullptr, handler) << "A failed allocation must not prevent a later retry.";
	EXPECT_EQ(CIPEndpoint(loopback, 30071U), handler->getServer()) << "Use the available family despite IPv6 preference.";
}
}
