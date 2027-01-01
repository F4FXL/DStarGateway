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

#include "DTGHandler.h"
#include "DTGProtocolHandlerPool.h"
#include "UDPReaderWriter.h"
#include <gtest/gtest.h>
#include <chrono>
#include <string>
#include <thread>

namespace {
using namespace std::string_literals;
const std::string module = "F5ZEE  C";

class DTGSession : public ::testing::Test, public IDTGEvents {
	void onDTGEvent(const std::string& repeater, DTGEvent event, const std::string& name) override
	{
		EXPECT_EQ(module, repeater) << "Report the module owning the session.";
		EXPECT_EQ(network.name, name) << "Identify the configured network, not the server address.";
		events.push_back(event);
	}

protected:
	std::vector<DTGEvent> events;
	CUDPReaderWriter server{"127.0.0.1", 0U};
	CIPEndpoint peer;
	TDTG network{"TEST", "127.0.0.1", 0U, "HamThingsTest"};
	TDTGInfo info;
	CDTGProtocolHandlerPool pool{"127.0.0.1", "", IPS_DUAL_PREFER_IPV6};
	CDTGProtocolHandlerPool dual{"127.0.0.1", "::1", IPS_DUAL_PREFER_IPV6};

	void SetUp() override
	{
		ASSERT_TRUE(server.open()) << "The local DTG server needs an ephemeral UDP port.";
		network.port = server.getPort();
		info.type = "REPEATER";
		CDTGHandler::setDTGProtocolHandlerPool(&pool);
	}

	void TearDown() override
	{
		CDTGHandler::finalise();
	}

	std::string read(CUDPReaderWriter& socket)
	{
		unsigned char data[256U];
		const int length = socket.read(data, sizeof(data), peer);
		return length > 0 ? std::string(reinterpret_cast<const char*>(data), length) : "";
	}

	void send(const std::string& data)
	{
		ASSERT_TRUE(server.write(reinterpret_cast<const unsigned char*>(data.data()), data.size(), peer))
			<< "Send the simulated server response to the module's source port.";
	}

	void login(CDTGHandler& session)
	{
		CDTGHandler::startup();
		ASSERT_EQ("DTG\x01" "F5ZEE  C\x01" "DStarGateway    ", read(server));
		const CIPEndpoint source = peer;
		send("DTG\x02" "F5ZEE  C\x00\x01\x02\x03\x04\x05\x06\x07\x08\x09\x0a\x0b\x0c\x0d\x0e\x0f"s);
		CDTGHandler::clock(1U);
		// Independent HMAC-SHA256 vectors for nonce 00..0f, 'F5ZEE  C' and 'DTG1'.
		const std::string mac = network.password.size() > 64U ?
			"\x33\x9f\x35\xc8\xc1\xff\x0e\xbf\x91\x0e\x83\x9d\x67\xb4\x33\xbc"
			"\x02\xb5\x0e\x06\xfc\x5c\xdc\x4f\xbe\x15\xbf\x97\xd8\xa2\x77\x12"s :
			"\xe7\x57\x96\x27\xb5\x5b\x79\x5a\x30\x49\x36\x34\xfa\x77\x5d\x68"
			"\x9b\xd3\xdb\x26\x5e\x50\x0a\x19\x75\x02\x96\xf2\x43\x47\x06\x4d"s;
		ASSERT_EQ("DTG\x03" "F5ZEE  C" + mac, read(server)) << "AUTH must use the exact binary challenge.";
		ASSERT_EQ(source, peer) << "The UDP endpoint must remain stable throughout login.";
		ASSERT_FALSE(session.isLinked()) << "AUTH alone must not establish the session.";
		send("DTG\x04" "F5ZEE  C");
		CDTGHandler::clock(1U);
		ASSERT_TRUE(session.isLinked()) << "A valid ACK completes login.";
		const auto station = read(server);
		ASSERT_EQ(244U, station.size()) << "Send station information immediately after ACK.";
		EXPECT_EQ("DTG\x09" "F5ZEE  CREPEATER    ", station.substr(0U, 24U));
	}
};

TEST_F(DTGSession, ReportsSessionTransitions)
{
	CDTGHandler::setEvents(this);
	CDTGHandler& session = *CDTGHandler::add(module, network, info, nullptr);
	ASSERT_NO_FATAL_FAILURE(login(session));
	std::vector<DTGEvent> expected{DTGEvent::Startup, DTGEvent::Established};
	EXPECT_EQ(expected, events) << "Only an authenticated session is established.";

	CDTGHandler::clock(30000U);
	ASSERT_FALSE(read(server).empty()) << "The timeout should restart login.";
	send("DTG\x05" "F5ZEE  C\x05");
	CDTGHandler::clock(1U);
	CDTGHandler::clock(1000U);
	ASSERT_FALSE(read(server).empty()) << "Retry after a busy reply.";
	expected.push_back(DTGEvent::Relinking);
	EXPECT_EQ(expected, events) << "Do not repeat relinking on every attempt.";

	send("DTG\x05" "F5ZEE  C\x02");
	CDTGHandler::clock(1U);
	expected.push_back(DTGEvent::Refused);
	EXPECT_EQ(expected, events) << "A wrong password ends the retry sequence.";
}

TEST_F(DTGSession, LoginPollAndTimeout)
{
	CDTGHandler& session = *CDTGHandler::add(module, network, info, nullptr);
	ASSERT_NO_FATAL_FAILURE(login(session));
	session.setWatchdog("mmdvm-test");
	ASSERT_EQ("mmdvm-test", read(server).substr(56U, 10U)) << "Publish the first controller poll.";
	session.setWatchdog("mmdvm-test");
	EXPECT_TRUE(read(server).empty()) << "An unchanged watchdog must not repeat INFO.";
	CDTGHandler::clock(4999U);
	EXPECT_TRUE(read(server).empty()) << "No early POLL.";
	CDTGHandler::clock(1U);
	EXPECT_EQ("DTG\x06" "F5ZEE  C", read(server));
	send("DTG\x06" "F5ZEE  C");
	CDTGHandler::clock(1U);
	CDTGHandler::clock(29999U);
	EXPECT_TRUE(session.isLinked()) << "A valid reply renews the 30 second timeout.";
	EXPECT_EQ("DTG\x06" "F5ZEE  C", read(server));
	CDTGHandler::clock(1U);
	EXPECT_FALSE(session.isLinked()) << "Outgoing polls cannot keep a silent server alive.";
	EXPECT_EQ("DTG\x01", read(server).substr(0U, 4U)) << "Restart login after 30 seconds of silence.";
}

TEST_F(DTGSession, CheckEndpointModuleAndState)
{
	CDTGHandler& session = *CDTGHandler::add(module, network, info, nullptr);
	CDTGHandler::startup();
	ASSERT_FALSE(read(server).empty());
	CUDPReaderWriter other("127.0.0.1", 0U);
	ASSERT_TRUE(other.open());
	const std::string challenge = "DTG\x02" "F5ZEE  C0123456789abcdef";
	ASSERT_TRUE(other.write(reinterpret_cast<const unsigned char*>(challenge.data()), challenge.size(), peer));
	send("DTG\x02" "F5ZEE  B0123456789abcdef");
	send("DTG\x04" "F5ZEE  C");
	CDTGHandler::clock(1U);
	EXPECT_FALSE(session.isLinked()) << "Ignore an unsolicited ACK before authentication.";
	EXPECT_TRUE(read(server).empty()) << "Ignore challenges for other modules and from other source ports.";
}

TEST_F(DTGSession, RefusalAndBackoff)
{
	CDTGHandler::add(module, network, info, nullptr);
	for (unsigned char reason : {1U, 2U, 4U}) {
		CDTGHandler::startup();
		ASSERT_FALSE(read(server).empty());
		send("DTG\x05" "F5ZEE  C" + std::string(1U, reason));
		CDTGHandler::clock(1U);
		CDTGHandler::clock(61000U);
		EXPECT_TRUE(read(server).empty()) << "Registration, password and version failures require intervention.";
	}

	CDTGHandler::startup();
	ASSERT_FALSE(read(server).empty());
	send("DTG\x05" "F5ZEE  C\x05");
	CDTGHandler::clock(1U);
	for (unsigned int seconds : {1U, 2U, 4U, 8U, 16U, 32U, 60U, 60U}) {
		CDTGHandler::clock(seconds * 1000U - 1U);
		EXPECT_TRUE(read(server).empty()) << "Wait for the complete retry interval.";
		CDTGHandler::clock(1U);
		EXPECT_EQ("DTG\x01", read(server).substr(0U, 4U)) << "Retry after " << seconds << " seconds.";
	}
}

TEST_F(DTGSession, SessionExpiredAndServerDisconnect)
{
	CDTGHandler::setEvents(this);
	network.password.assign(80U, 'X');
	CDTGHandler& session = *CDTGHandler::add(module, network, info, nullptr);
	ASSERT_NO_FATAL_FAILURE(login(session));
	send("DTG\x05" "F5ZEE  C\x03");
	CDTGHandler::clock(1U);
	EXPECT_FALSE(session.isLinked());
	EXPECT_EQ("DTG\x01", read(server).substr(0U, 4U)) << "NAK 3 requires immediate reauthentication.";
	send("DTG\x07" "F5ZEE  C");
	CDTGHandler::clock(1U);
	EXPECT_EQ("DTG\x08" "F5ZEE  C", read(server)) << "Acknowledge the server's disconnect.";
	const std::vector<DTGEvent> expected{DTGEvent::Startup, DTGEvent::Established,
	                                    DTGEvent::Relinking, DTGEvent::Closed};
	EXPECT_EQ(expected, events) << "An expired session retries, a server disconnect closes it.";
	CDTGHandler::clock(60000U);
	EXPECT_TRUE(read(server).empty()) << "Respect a server-initiated shutdown.";
}

TEST_F(DTGSession, GracefulShutdown)
{
	CDTGHandler& session = *CDTGHandler::add(module, network, info, nullptr);
	ASSERT_NO_FATAL_FAILURE(login(session));
	session.disconnect();
	ASSERT_EQ("DTG\x07" "F5ZEE  C", read(server));
	CDTGHandler::clock(1000U);
	EXPECT_EQ("DTG\x07" "F5ZEE  C", read(server)) << "Retry after one second.";
	send("DTG\x08" "F5ZEE  C");
	CDTGHandler::clock(1U);
	EXPECT_FALSE(session.isDisconnecting()) << "Stop retrying as soon as the server acknowledges.";
	CDTGHandler::clock(5000U);
	EXPECT_TRUE(read(server).empty());

	ASSERT_NO_FATAL_FAILURE(login(session));
	session.disconnect();
	for (unsigned int i = 0U; i < 4U; ++i) {
		EXPECT_EQ("DTG\x07" "F5ZEE  C", read(server)) << "Initial disconnect plus three retries.";
		CDTGHandler::clock(1000U);
	}
	EXPECT_FALSE(session.isDisconnecting()) << "An unreachable server must not block shutdown.";
	EXPECT_TRUE(read(server).empty());
}

TEST_F(DTGSession, CollectiveStartupAndClock)
{
	CDTGHandler::add(module, network, info, nullptr);
	CDTGHandler::add("F5ZEE  B", network, info, nullptr);
	EXPECT_TRUE(read(server).empty()) << "Registration must not open a session before gateway startup.";
	CDTGHandler::startup();
	const std::string first = read(server);
	const std::string second = read(server);
	ASSERT_EQ("DTG\x01" "F5ZEE  C", first.substr(0U, 12U));
	ASSERT_EQ("DTG\x01" "F5ZEE  B", second.substr(0U, 12U));
	CDTGHandler::clock(999U);
	EXPECT_TRUE(read(server).empty()) << "Each module must advance exactly once per gateway tick.";
	CDTGHandler::clock(1U);
	EXPECT_EQ(first, read(server)) << "Retry the first unanswered login.";
	EXPECT_EQ(second, read(server)) << "Retry the second module independently.";
	CDTGHandler::unlink();
	CDTGHandler::clock(60000U);
	EXPECT_TRUE(read(server).empty()) << "Pending logins must stop without sending DISCONNECT or retrying.";
}

TEST_F(DTGSession, FinaliseReleasesSessions)
{
	CDTGHandler::add(module, network, info, nullptr);
	CDTGHandler::startup();
	ASSERT_FALSE(read(server).empty());
	const auto port = peer.getPort();
	CDTGHandler::finalise();
	CUDPReaderWriter probe("127.0.0.1", port);
	EXPECT_TRUE(probe.open()) << "Finalise must release the transport while its pool is still alive.";
	CDTGHandler::setDTGProtocolHandlerPool(&pool);
	CDTGHandler::startup();
	CDTGHandler::clock(60000U);
	EXPECT_TRUE(read(server).empty()) << "No previous module may survive a gateway restart.";
}

TEST_F(DTGSession, IndependentModules)
{
	CDTGHandler& first = *CDTGHandler::add(module, network, info, nullptr);
	ASSERT_NO_FATAL_FAILURE(login(first));
	const auto firstPort = peer.getPort();
	CDTGHandler::add("F5ZEE  B", network, info, nullptr);
	CDTGHandler::startup();
	ASSERT_EQ("DTG\x01" "F5ZEE  B", read(server).substr(0U, 12U));
	EXPECT_NE(firstPort, peer.getPort()) << "Each module needs its own UDP port.";
	send("DTG\x05" "F5ZEE  B\x02");
	CDTGHandler::clock(1U);
	EXPECT_TRUE(first.isLinked()) << "A refusal on B must not affect C.";
}

TEST_F(DTGSession, ResolveLocalhostWithoutBlocking)
{
	network.address = "localhost";
	CDTGHandler::add(module, network, info, nullptr);
	CDTGHandler::startup();
	for (unsigned int i = 0U; i < 200U; ++i) {
		CDTGHandler::clock(0U);
		if (read(server).substr(0U, 4U) == "DTG\x01")
			return;
		std::this_thread::sleep_for(std::chrono::milliseconds(5));
	}
	FAIL() << "Resolve localhost and use IPv4 when the module has no IPv6 socket.";
}

TEST_F(DTGSession, IPv6Login)
{
	CUDPReaderWriter ipv6("::1", 0U);
	if (!ipv6.open())
		GTEST_SKIP() << "IPv6 loopback is unavailable.";
	network.address = "::1";
	network.port = ipv6.getPort();
	CDTGHandler::setDTGProtocolHandlerPool(&dual);
	CDTGHandler::add(module, network, info, nullptr);
	CDTGHandler::startup();
	EXPECT_EQ("DTG\x01" "F5ZEE  C", read(ipv6).substr(0U, 12U)) << "Use the IPv6 server endpoint.";
	EXPECT_TRUE(peer.getAddress().isIPv6());
}
}
