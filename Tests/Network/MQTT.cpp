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
#include <gtest/gtest.h>
#include <arpa/inet.h>
#include <poll.h>
#include <unistd.h>
#include <chrono>
#include <thread>

// The loopback peer only implements CONNECT/CONNACK. No broker is required in CI.
class MQTTConnectionTest : public ::testing::Test {
protected:
	TMQTT config{};
	int listener = -1;
	int peer = -1;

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
};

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
	ASSERT_NO_FATAL_FAILURE(acceptClient());
	const unsigned char accepted[] = {0x20, 0x02, 0x00, 0x00};
	ASSERT_EQ(4, send(peer, accepted, sizeof(accepted), MSG_NOSIGNAL))
		<< "The broker should acknowledge the clean session.";
	for (int i = 0; i < 300 && !client.isConnected(); ++i)
		std::this_thread::sleep_for(std::chrono::milliseconds(10));
	ASSERT_TRUE(client.isConnected()) << "Successful CONNACK should establish the MQTT session.";
	close(peer);
	peer = -1;
	for (int i = 0; i < 300 && client.isConnected(); ++i)
		std::this_thread::sleep_for(std::chrono::milliseconds(10));
	EXPECT_FALSE(client.isConnected()) << "Losing the broker should invalidate the session.";
}
#endif
