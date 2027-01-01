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

#include "MQTTRemoteClient.h"

#ifdef USE_MQTT
#include <chrono>
#include <cstdio>
#include <memory>
#include <mosquitto.h>

bool CMQTTRemoteClient::send(const TRemoteGateway& gateway, const std::string& command)
{
	const std::string request = gateway.m_prefix + "/command";
	const std::string response = gateway.m_prefix + "/response";
	if (mosquitto_pub_topic_check(request.c_str()) != MOSQ_ERR_SUCCESS) {
		std::fprintf(stderr, "dgwremotecontrol: invalid MQTT prefix\n");
		return false;
	}

	// All callbacks run synchronously inside mosquitto_loop. Never reconnect
	// or resend a command if the broker disappears before the gateway replies.
	struct Exchange {
		const std::string& request;
		const std::string& response;
		const std::string& command;
		bool sent = false;
		int error = MOSQ_ERR_SUCCESS;
		std::string reply{};
	} exchange{request, response, command};

	if (mosquitto_lib_init() != MOSQ_ERR_SUCCESS) {
		std::fprintf(stderr, "dgwremotecontrol: MQTT initialization failed\n");
		return false;
	}
	std::unique_ptr<mosquitto, decltype(&mosquitto_destroy)> client(
		mosquitto_new(nullptr, true, &exchange), mosquitto_destroy);
	if (!client) {
		mosquitto_lib_cleanup();
		std::fprintf(stderr, "dgwremotecontrol: MQTT client creation failed\n");
		return false;
	}

	mosquitto_connect_callback_set(client.get(), [](mosquitto* broker, void* context, int result) {
		auto& state = *static_cast<Exchange*>(context);
		if (result == 0)
			state.error = mosquitto_subscribe(broker, nullptr, state.response.c_str(), 2);
		else
			state.error = MOSQ_ERR_CONN_REFUSED;
	});
	mosquitto_subscribe_callback_set(client.get(), [](mosquitto* broker, void* context, int, int count, const int* granted) {
		auto& state = *static_cast<Exchange*>(context);
		if (count != 1 || granted[0] > 2) {
			state.error = MOSQ_ERR_ACL_DENIED;
			return;
		}

		// Wait for SUBACK before sending, otherwise a fast ACK can be lost.
		state.error = mosquitto_publish(broker, nullptr, state.request.c_str(),
		                                static_cast<int>(state.command.size()), state.command.data(), 2, false);
		state.sent = state.error == MOSQ_ERR_SUCCESS;
	});
	mosquitto_message_callback_set(client.get(), [](mosquitto*, void* context, const mosquitto_message* message) {
		auto& state = *static_cast<Exchange*>(context);
		if (!state.sent || message->retain || message->payloadlen <= 0 || message->payloadlen > 1024)
			return;

		const std::string payload(static_cast<const char*>(message->payload), message->payloadlen);
		if (payload == "ACK" || payload == "NAK" || payload.compare(0, 4, "NAK ") == 0)
			state.reply = payload;
	});

	int rc = MOSQ_ERR_SUCCESS;
	if (!gateway.m_username.empty())
		rc = mosquitto_username_pw_set(client.get(), gateway.m_username.c_str(), gateway.m_password.c_str());
	if (rc == MOSQ_ERR_SUCCESS)
		rc = mosquitto_connect(client.get(), gateway.m_address.c_str(), gateway.m_port, 30);

	const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(5);
	while (rc == MOSQ_ERR_SUCCESS && exchange.reply.empty() && std::chrono::steady_clock::now() < deadline) {
		rc = mosquitto_loop(client.get(), 100, 1);
		if (exchange.error != MOSQ_ERR_SUCCESS)
			rc = exchange.error;
	}
	mosquitto_disconnect(client.get());
	client.reset();
	mosquitto_lib_cleanup();

	if (exchange.reply == "ACK") {
		std::printf("dgwremotecontrol: command accepted by the gateway\n");
		return true;
	}
	if (!exchange.reply.empty())
		std::fprintf(stderr, "dgwremotecontrol: %s\n", exchange.reply.c_str());
	else
		std::fprintf(stderr, "dgwremotecontrol: MQTT %s (%s)\n",
		             rc == MOSQ_ERR_SUCCESS ? "timeout" : mosquitto_strerror(rc),
		             exchange.sent ? "command outcome unknown" : "command not sent");
	return false;
}
#endif
