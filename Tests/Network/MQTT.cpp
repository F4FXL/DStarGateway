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

#ifdef USE_MQTT
#include "../../DStarGateway/MQTTConnection.h"
#include "../../DStarGateway/LogMQTTTarget.h"
#include "../../DStarGateway/MQTTEvents.h"
#include "../../DStarGateway/RemoteMQTTHandler.h"
#include "DummyRepeaterProtocolHandler.h"
#include "RepeaterHandler.h"
#include <nlohmann/json.hpp>
#include <gtest/gtest.h>
#include <arpa/inet.h>
#include <poll.h>
#include <unistd.h>
#include <chrono>
#include <thread>

// Use a loopback peer to inspect MQTT packets. No broker is required in CI.
class MQTTConnectionTest : public ::testing::Test {
protected:
	TMQTT config{};
	int listener = -1;
	int peer = -1;
	unsigned int publication = 0U;

	void SetUp() override
	{
		listener = socket(AF_INET, SOCK_STREAM, 0);
		ASSERT_GE(listener, 0) << "The simulated broker needs a TCP socket.";
		sockaddr_in address{};
		address.sin_family = AF_INET;
		address.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
		socklen_t length = sizeof(address);
		ASSERT_EQ(0, bind(listener, reinterpret_cast<sockaddr*>(&address), length))
			<< "The simulated broker needs a free loopback port.";
		ASSERT_EQ(0, getsockname(listener, reinterpret_cast<sockaddr*>(&address), &length))
			<< "The client needs the port assigned by the kernel.";
		ASSERT_EQ(0, listen(listener, 1)) << "The simulated broker must accept connections.";
		config.enabled = true;
		config.address = "127.0.0.1";
		config.port = ntohs(address.sin_port);
		config.keepalive = 60U;
		config.name = "test-gateway";
	}

	void TearDown() override
	{
		if (peer >= 0)
			close(peer);
		if (listener >= 0)
			close(listener);
	}

	void acceptClient()
	{
		pollfd incoming{listener, POLLIN, 0};
		ASSERT_EQ(1, poll(&incoming, 1, 3000)) << "The client should contact the broker.";
		peer = accept(listener, nullptr, nullptr);
		ASSERT_GE(peer, 0) << "The simulated broker should accept the client.";
		pollfd packet{peer, POLLIN, 0};
		ASSERT_EQ(1, poll(&packet, 1, 3000)) << "The client should send CONNECT.";
		unsigned char data[256];
		ASSERT_GT(recv(peer, data, sizeof(data), 0), 0) << "Expected an MQTT packet.";
		ASSERT_EQ(0x10, data[0]) << "The first MQTT packet should be CONNECT.";
	}

	void connectClient(CMQTTConnection& client)
	{
		ASSERT_NO_FATAL_FAILURE(acceptClient());
		const unsigned char accepted[] = {0x20, 0x02, 0x00, 0x00};
		ASSERT_EQ(4, send(peer, accepted, sizeof(accepted), MSG_NOSIGNAL))
			<< "The broker should acknowledge the clean session.";
		for (int i = 0; i < 300 && !client.isConnected(); ++i)
			std::this_thread::sleep_for(std::chrono::milliseconds(10));
		ASSERT_TRUE(client.isConnected()) << "Successful CONNACK should establish the MQTT session.";
	}

	void readPublication(const std::string& suffix, bool retain, std::string& payload)
	{
		const timeval timeout{3, 0};
		ASSERT_EQ(0, setsockopt(peer, SOL_SOCKET, SO_RCVTIMEO, &timeout, sizeof(timeout)))
			<< "A missing PUBLISH must not block the test indefinitely.";
		unsigned char header[2];
		ASSERT_EQ(2, recv(peer, header, sizeof(header), MSG_WAITALL)) << "Expected an MQTT header.";
		ASSERT_EQ(retain ? 0x35 : 0x34, header[0]) << "Check QoS 2, retain and duplicate flags.";
		const std::string topic = config.name + "/" + suffix;
		// JSON packets can exceed the single-byte remaining length used by short logs.
		unsigned int length = header[1] & 0x7FU;
		if (header[1] & 0x80U) {
			unsigned char next;
			ASSERT_EQ(1, recv(peer, &next, 1, MSG_WAITALL)) << "Missing MQTT length continuation.";
			ASSERT_LT(next, 128U) << "Test packets should use at most two length bytes.";
			length += next * 128U;
		}
		ASSERT_GE(length, 4U + topic.size()) << "Missing topic or QoS packet identifier.";
		std::string body(length, '\0');
		ASSERT_EQ(static_cast<ssize_t>(length), recv(peer, body.data(), body.size(), MSG_WAITALL))
			<< "Expected the complete MQTT publish packet.";
		EXPECT_EQ(0, body[0]) << "The test topic length fits in one byte.";
		EXPECT_EQ(topic.size(), static_cast<unsigned char>(body[1])) << "Unexpected topic length.";
		EXPECT_EQ(topic, body.substr(2, topic.size())) << "Use the configured name as the topic prefix.";
		payload = body.substr(4 + topic.size());

		// Preserve the wire payload before expectLink removes the timestamp.
		if (suffix == "json" || suffix.compare(0, 5, "json/") == 0)
			RecordProperty("mqtt_payload_" + std::to_string(++publication), payload);
	}

	void expectLog(const std::string& expected)
	{
		std::string payload;
		ASSERT_NO_FATAL_FAILURE(readPublication("log", false, payload));
		EXPECT_EQ(expected, payload) << "Keep the G4KLX timestamp and level format.";
	}

	void expectLink(const std::string& suffix, const nlohmann::json& expected)
	{
		std::string payload;
		ASSERT_NO_FATAL_FAILURE(readPublication(suffix, true, payload));
		auto data = nlohmann::json::parse(payload);
		ASSERT_TRUE(data.at("link").at("timestamp").is_string()) << "Each link event needs a timestamp.";
		data.at("link").erase("timestamp");
		EXPECT_EQ(expected, data.at("link")) << "Check the dashboard fields on " << suffix;
	}
};

TEST_F(MQTTConnectionTest, RemoteSubscriptionAndRetainedCommands)
{
	CMQTTConnection client(config, true);
	client.start();
	ASSERT_NO_FATAL_FAILURE(connectClient(client));

	const timeval timeout{3, 0};
	ASSERT_EQ(0, setsockopt(peer, SOL_SOCKET, SO_RCVTIMEO, &timeout, sizeof(timeout)))
		<< "A missing SUBSCRIBE must not block the test.";
	const std::string topic = config.name + "/command";
	std::string packet(7U + topic.size(), '\0');
	ASSERT_EQ(static_cast<ssize_t>(packet.size()), recv(peer, packet.data(), packet.size(), MSG_WAITALL))
		<< "Remote control should subscribe on connection.";
	EXPECT_EQ(0x82, static_cast<unsigned char>(packet[0])) << "Expected SUBSCRIBE.";
	EXPECT_EQ(topic, packet.substr(6U, topic.size())) << "Subscribe only to the configured command topic.";
	EXPECT_EQ(2, packet.back()) << "Request QoS 2.";

	std::string response{"\x90\x03", 2};
	response += packet.substr(2U, 2U);
	response += '\x02';
	auto append = [&response](const std::string& name, const std::string& text, bool retained) {
		response += retained ? '\x31' : '\x30';
		response += static_cast<char>(2U + name.size() + text.size());
		response += '\0';
		response += static_cast<char>(name.size());
		response += name + text;
	};
	append(topic, "Link F4FXL__B fixed DCS208_B", true);
	append("other/command", "Callsigns", false);
	append(topic, "Repeater F4FXL__B", false);
	ASSERT_EQ(static_cast<ssize_t>(response.size()), send(peer, response.data(), response.size(), MSG_NOSIGNAL))
		<< "Send a retained command, another gateway's topic and one live request.";
	std::string command;
	for (int i = 0; i < 300 && !client.readCommand(command); ++i)
		std::this_thread::sleep_for(std::chrono::milliseconds(10));
	EXPECT_EQ("Repeater F4FXL__B", command) << "Only live commands on the exact topic should reach the gateway.";
	EXPECT_FALSE(client.readCommand(command)) << "A command should be consumed only once.";
}

TEST_F(MQTTConnectionTest, RemoteDisabledByDefault)
{
	CMQTTConnection client(config);
	client.start();
	ASSERT_NO_FATAL_FAILURE(connectClient(client));
	ASSERT_TRUE(client.publish("response", "ACK")) << "The transport should accept a response.";
	std::string payload;
	ASSERT_NO_FATAL_FAILURE(readPublication("response", false, payload));
	EXPECT_EQ("ACK", payload) << "Without opt-in no SUBSCRIBE should precede the non-retained PUBLISH.";
}

class MQTTCommandsTest : public ::testing::Test {
protected:
	TMQTT settings{};
	CMQTTConnection client{settings, true};
	CRemoteMQTTHandler remote{client};
	CDummyRepeaterProtocolHandler controller;

	void SetUp() override
	{
		CRepeaterHandler::initialise(2U);
		for (const auto* band : {"B", "C"})
			CRepeaterHandler::add("F4FXL", band, "127.0.0.1", 20011U, HW_DUMMY,
				"", false, RECONNECT_NEVER, false, 0.0, 0.0, 0.0, 0.0, 0.0, 0.0,
				"", "", "", &controller, 0U, 0U, 0U);
	}

	void TearDown() override { CRepeaterHandler::finalise(); }
};

TEST_F(MQTTCommandsTest, NoAnonymousUDP)
{
	EXPECT_FALSE(remote.openUDP("", 4242U, "127.0.0.1", ""))
		<< "A global enable without a password must never open UDP.";
	remote.process();
	EXPECT_EQ("Callsigns R:F4FXL__B R:F4FXL__C", remote.processCommand("Callsigns"))
		<< "An unavailable UDP listener must not prevent MQTT commands.";
}

TEST_F(MQTTCommandsTest, RemoteTextFormat)
{
	EXPECT_EQ("Callsigns R:F4FXL__B R:F4FXL__C", remote.processCommand("Callsigns"))
		<< "List both DV modules with underscores in place of spaces.";
	EXPECT_EQ("Repeater F4FXL  C never ", remote.processCommand("Repeater F4FXL__C"))
		<< "The detail response preserves D-Star padding and the empty startup reflector.";
	EXPECT_EQ("ACK", remote.processCommand("Link F4FXL__B never ________"))
		<< "Eight underscores explicitly request an empty D-Star destination.";
	EXPECT_EQ("ACK", remote.processCommand("Unlink F4FXL__B DCS DCS208_B"))
		<< "ACK confirms dispatch, even if the module is already unlinked.";
}

TEST_F(MQTTCommandsTest, RejectMalformedCommands)
{
	for (const std::string request : {"", "Unknown", "Callsigns extra", "Repeater", "Repeater F4FXL__D",
	     "Repeater F4FXL__Bx", "Link F4FXL__B 7 DCS208_B", "Link F4FXL__B never",
	     "Link F4FXL__B never DCS208_Bx", "Unlink F4FXL__B unknown DCS208_B"}) {
		EXPECT_EQ(0U, remote.processCommand(request).find("NAK ")) << "Reject malformed request: " << request;
	}
	EXPECT_EQ(0U, remote.processCommand(std::string("Callsigns\0x", 11U)).find("NAK "))
		<< "Embedded NUL must not turn a binary message into a valid command.";
}

TEST_F(MQTTConnectionTest, Disabled)
{
	config.enabled = false;
	CMQTTConnection client(config);
	client.start();
	pollfd incoming{listener, POLLIN, 0};
	EXPECT_EQ(0, poll(&incoming, 1, 100)) << "Disabled MQTT must not contact the broker.";
}

TEST_F(MQTTConnectionTest, StopBeforeAcknowledgement)
{
	CMQTTConnection client(config);
	client.start();
	ASSERT_NO_FATAL_FAILURE(acceptClient());
	EXPECT_FALSE(client.isConnected()) << "TCP alone does not establish an MQTT session.";
	client.stop();
	EXPECT_FALSE(client.isConnected()) << "Stopping must also work while waiting for CONNACK.";
}

TEST_F(MQTTConnectionTest, ConnectionState)
{
	CMQTTConnection client(config);
	client.start();
	ASSERT_NO_FATAL_FAILURE(connectClient(client));
	close(peer);
	peer = -1;
	for (int i = 0; i < 300 && client.isConnected(); ++i)
		std::this_thread::sleep_for(std::chrono::milliseconds(10));
	EXPECT_FALSE(client.isConnected()) << "Losing the broker should invalidate the session.";
}

TEST_F(MQTTConnectionTest, LogWireFormat)
{
	CMQTTConnection client(config);
	CLogMQTTTarget target(LOG_TRACE, client);
	const auto timestamp = std::chrono::system_clock::from_time_t(0) + std::chrono::milliseconds(7);
	target.printLog({timestamp, LOG_ERROR, "Offline"});
	client.start();
	ASSERT_NO_FATAL_FAILURE(connectClient(client));

	for (const auto& item : {std::make_pair(LOG_TRACE, 'T'), std::make_pair(LOG_DEBUG, 'D'),
	                         std::make_pair(LOG_INFO, 'I'), std::make_pair(LOG_WARNING, 'W'),
	                         std::make_pair(LOG_ERROR, 'E'), std::make_pair(LOG_FATAL, 'F')}) {
		target.printLog({timestamp, item.first, "DCS208 B 50%"});
		ASSERT_NO_FATAL_FAILURE(expectLog(std::string(1, item.second) + ": 1970-01-01 00:00:00.007 DCS208 B 50%"));
	}
}

TEST_F(MQTTConnectionTest, UnacknowledgedPublicationsAreBounded)
{
	CMQTTConnection client(config);
	client.start();
	ASSERT_NO_FATAL_FAILURE(connectClient(client));
	// This peer never acknowledges PUBLISH, so even messages sent to the socket count.
	for (unsigned int i = 0; i < 256U; ++i)
		ASSERT_TRUE(client.publish("log", "test")) << "The session should accept up to 256 messages.";
	EXPECT_FALSE(client.publish("log", "overflow")) << "A stalled broker must not grow the queue indefinitely.";
	client.stop();
	EXPECT_FALSE(client.publish("log", "offline")) << "Stopped sessions must reject new messages.";
}

TEST_F(MQTTConnectionTest, DashboardRestoresBothModulesAfterLateConnection)
{
	CMQTTConnection client(config);
	CMQTTEvents events(client);
	events.onLinkEvent("F4FXL  B", LinkEvent::Startup, LS_LINKING_DCS, "DCS208 B");
	events.onLinkEvent("F4FXL  B", LinkEvent::Established, LS_LINKED_DCS, "DCS208 B");
	events.onLinkEvent("F4FXL  C", LinkEvent::Refused, LS_NONE, "");
	client.start();
	ASSERT_NO_FATAL_FAILURE(connectClient(client));
	events.process();

	std::string payload;
	ASSERT_NO_FATAL_FAILURE(readPublication("json", false, payload));
	const auto status = nlohmann::json::parse(payload).at("status");
	EXPECT_EQ("DStarGateway is starting", status.at("message")) << "Announce startup once the broker accepts the session.";
	const auto timestamp = status.at("timestamp").get<std::string>();
	ASSERT_EQ(24U, timestamp.size()) << "Use UTC with three fractional digits.";
	EXPECT_EQ('Z', timestamp.back()) << "The timestamp must identify UTC.";

	const nlohmann::json linked{{"action", "linking"}, {"reason", "established"},
		{"repeater", "F4FXL  B"}, {"protocol", "dcs"}, {"reflector", "DCS208 B"}};
	const nlohmann::json failed{{"action", "failed"}, {"reason", "refused"}, {"repeater", "F4FXL  C"}};
	ASSERT_NO_FATAL_FAILURE(expectLink("json", failed));
	ASSERT_NO_FATAL_FAILURE(expectLink("json/F4FXL/B", linked));
	ASSERT_NO_FATAL_FAILURE(expectLink("json/F4FXL/C", failed));

	events.process();
	events.stop();
	ASSERT_NO_FATAL_FAILURE(readPublication("json", false, payload));
	EXPECT_EQ("DStarGateway is stopping", nlohmann::json::parse(payload).at("status").at("message"))
		<< "A normal tick must not repeat the snapshot before shutdown.";
}

TEST_F(MQTTConnectionTest, DashboardRestoresDTGAndReflectorOnSameModule)
{
	CMQTTConnection client(config);
	CMQTTEvents events(client);
	client.start();
	ASSERT_NO_FATAL_FAILURE(connectClient(client));
	events.process();
	std::string payload;
	ASSERT_NO_FATAL_FAILURE(readPublication("json", false, payload));

	events.onLinkEvent("F4FXL  B", LinkEvent::Established, LS_LINKED_DCS, "DCS208 B");
	const nlohmann::json dcs{{"action", "linking"}, {"reason", "established"},
		{"repeater", "F4FXL  B"}, {"protocol", "dcs"}, {"reflector", "DCS208 B"}};
	ASSERT_NO_FATAL_FAILURE(expectLink("json", dcs));
	ASSERT_NO_FATAL_FAILURE(expectLink("json/F4FXL/B", dcs));

	nlohmann::json dtg{{"action", "linking"}, {"reason", "startup"},
		{"repeater", "F4FXL  B"}, {"protocol", "dtg"}, {"reflector", "HAMTHNG"}};
	events.onDTGEvent("F4FXL  B", DTGEvent::Startup, "HAMTHNG");
	ASSERT_NO_FATAL_FAILURE(expectLink("json", dtg));
	ASSERT_NO_FATAL_FAILURE(expectLink("json/F4FXL/B/dtg", dtg));

	// A new broker session must restore both states, without replaying missed transitions.
	client.stop();
	close(peer);
	peer = -1;
	events.onDTGEvent("F4FXL  B", DTGEvent::Relinking, "HAMTHNG");
	events.onDTGEvent("F4FXL  B", DTGEvent::Established, "HAMTHNG");
	client.start();
	ASSERT_NO_FATAL_FAILURE(connectClient(client));
	events.process();
	dtg["reason"] = "established";
	ASSERT_NO_FATAL_FAILURE(expectLink("json", dtg));
	ASSERT_NO_FATAL_FAILURE(expectLink("json/F4FXL/B", dcs));
	ASSERT_NO_FATAL_FAILURE(expectLink("json/F4FXL/B/dtg", dtg));

	events.onDTGEvent("F4FXL  B", DTGEvent::Relinking, "HAMTHNG");
	dtg["action"] = "relinking";
	dtg.erase("reason");
	ASSERT_NO_FATAL_FAILURE(expectLink("json", dtg));
	ASSERT_NO_FATAL_FAILURE(expectLink("json/F4FXL/B/dtg", dtg));

	// Failures on the shared topic must still identify the DTG network.
	for (DTGEvent event : {DTGEvent::Refused, DTGEvent::Closed}) {
		events.onDTGEvent("F4FXL  B", event, "HAMTHNG");
		dtg["action"] = "failed";
		dtg["reason"] = event == DTGEvent::Refused ? "refused" : "closed";
		ASSERT_NO_FATAL_FAILURE(expectLink("json", dtg));
		ASSERT_NO_FATAL_FAILURE(expectLink("json/F4FXL/B/dtg", dtg));
	}
}

TEST_F(MQTTConnectionTest, DashboardPublishesLiveChangesOnBothTopics)
{
	CMQTTConnection client(config);
	CMQTTEvents events(client);
	client.start();
	ASSERT_NO_FATAL_FAILURE(connectClient(client));
	events.process();
	std::string payload;
	ASSERT_NO_FATAL_FAILURE(readPublication("json", false, payload));

	events.onLinkEvent("F4FXL  B", LinkEvent::User, LS_LINKING_DEXTRA, "XRF208 B");
	nlohmann::json link{{"action", "linking"}, {"reason", "user"}, {"repeater", "F4FXL  B"},
		{"protocol", "dextra"}, {"reflector", "XRF208 B"}};
	ASSERT_NO_FATAL_FAILURE(expectLink("json", link));
	ASSERT_NO_FATAL_FAILURE(expectLink("json/F4FXL/B", link));

	events.onLinkEvent("F4FXL  B", LinkEvent::Relinking, LS_LINKING_DEXTRA, "XRF208 B");
	link["action"] = "relinking";
	link.erase("reason");
	ASSERT_NO_FATAL_FAILURE(expectLink("json", link));
	ASSERT_NO_FATAL_FAILURE(expectLink("json/F4FXL/B", link));

	events.onLinkEvent("F4FXL  B", LinkEvent::UserUnlink, LS_NONE, "");
	const nlohmann::json unlinked{{"action", "unlinked"}, {"reason", "user"}, {"repeater", "F4FXL  B"}};
	ASSERT_NO_FATAL_FAILURE(expectLink("json", unlinked));
	ASSERT_NO_FATAL_FAILURE(expectLink("json/F4FXL/B", unlinked));
}
#endif
