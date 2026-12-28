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

#include "MQTTConnection.h"

#ifdef USE_MQTT
#include "Log.h"
#include <mosquitto.h>
#include <chrono>
#include <memory>
#include <utility>

static constexpr unsigned int MQTT_MAX_COMMANDS = 32U;
static constexpr int MQTT_MAX_COMMAND_LENGTH = 128;
static constexpr unsigned int MQTT_MAX_OUTSTANDING = 256U;
static constexpr auto MQTT_CONNECT_TIMEOUT = std::chrono::seconds(10);
static constexpr auto MQTT_RETRY_DELAY = std::chrono::seconds(5);

CMQTTConnection::CMQTTConnection(const TMQTT& config, bool remoteEnabled) :
m_config(config),
m_remoteEnabled(remoteEnabled)
{
}

CMQTTConnection::~CMQTTConnection()
{
	stop();
}

// The gateway owns one connection. Start and stop it from the application thread.
void CMQTTConnection::start()
{
	if (!m_config.enabled || m_thread.joinable())
		return;

	if (mosquitto_lib_init() != MOSQ_ERR_SUCCESS) {
		CLog::logError("MQTT: failed to initialise libmosquitto");
		return;
	}

	m_stopping = false;
	try {
		m_thread = std::thread(&CMQTTConnection::run, this);
	} catch (const std::system_error& error) {
		mosquitto_lib_cleanup();
		CLog::logError("MQTT: failed to start worker: %s", error.what());
	}
}

void CMQTTConnection::stop()
{
	if (!m_thread.joinable())
		return;

	{
		std::lock_guard lock(m_mutex);
		m_stopping = true;
	}
	m_changed.notify_one();
	m_thread.join();
	mosquitto_lib_cleanup();
}

bool CMQTTConnection::isConnected() const
{
	std::lock_guard lock(m_mutex);
	return m_connected;
}

// Zero means offline. A new session requires a fresh dashboard snapshot.
unsigned int CMQTTConnection::session() const
{
	std::lock_guard lock(m_mutex);
	return m_connected && !m_stopping && !m_failed ? m_session : 0U;
}

void CMQTTConnection::flush()
{
	// Only used during shutdown. A silent broker must not hold up the gateway.
	std::unique_lock lock(m_mutex);
	m_drained.wait_for(lock, std::chrono::milliseconds(500), [this] {
		return !m_connected || (m_pending.empty() && m_inFlight == 0U);
	});
}

bool CMQTTConnection::publish(const std::string& topic, std::string payload, bool retain)
{
	// log targets run under the CLog mutex. Never call Mosquitto or log here.
	std::lock_guard lock(m_mutex);
	if (!m_connected || m_stopping || m_failed || m_pending.size() + m_inFlight >= MQTT_MAX_OUTSTANDING)
		return false;

	m_pending.push_back({m_config.name + "/" + topic, std::move(payload), retain});
	m_changed.notify_one();
	return true;
}

bool CMQTTConnection::readCommand(std::string& command)
{
	if (!m_remoteEnabled)
		return false;

	std::lock_guard lock(m_mutex);
	if (!m_connected || m_stopping || m_failed || m_commands.empty())
		return false;

	command = std::move(m_commands.front());
	m_commands.pop_front();
	return true;
}

void CMQTTConnection::onMessage(mosquitto*, void* context, const mosquitto_message* message)
{
	auto& self = *static_cast<CMQTTConnection*>(context);
	// A retained snapshot delivered on subscription must never operate a repeater.
	if (message->retain || message->payloadlen <= 0 || message->payloadlen > MQTT_MAX_COMMAND_LENGTH ||
	    self.m_config.name + "/command" != message->topic)
		return;

	std::lock_guard lock(self.m_mutex);
	if (self.m_connected && !self.m_failed && !self.m_stopping && self.m_commands.size() < MQTT_MAX_COMMANDS)
		self.m_commands.emplace_back(static_cast<const char*>(message->payload), message->payloadlen);
}

void CMQTTConnection::onSubscribe(mosquitto*, void*, int, int count, const int* granted)
{
	if (count != 1 || granted[0] == 0x80)
		CLog::logWarning("MQTT: broker rejected remote command subscription");
	else
		CLog::logInfo("MQTT: subscribed to remote commands");
}

void CMQTTConnection::sendPending(mosquitto* client, std::unique_lock<std::mutex>& lock)
{
	while (!m_stopping && !m_failed) {
		m_changed.wait(lock, [this] { return m_stopping || m_failed || !m_pending.empty(); });
		if (m_stopping || m_failed)
			break;

		auto item = std::move(m_pending.front());
		m_pending.pop_front();
		// Count QoS 2 messages until PUBCOMP, including those queued by libmosquitto.
		++m_inFlight;
		lock.unlock();
		const int rc = mosquitto_publish(client, nullptr, item.topic.c_str(),
			static_cast<int>(item.payload.size()), item.payload.data(), 2, item.retain);
		lock.lock();
		if (rc != MOSQ_ERR_SUCCESS) {
			--m_inFlight;
			m_drained.notify_all();
		}
	}
}

void CMQTTConnection::onPublish(mosquitto*, void* context, int)
{
	auto& self = *static_cast<CMQTTConnection*>(context);
	std::lock_guard lock(self.m_mutex);
	--self.m_inFlight;
	if (self.m_inFlight == 0U && self.m_pending.empty())
		self.m_drained.notify_all();
}

void CMQTTConnection::run()
{
	std::unique_lock lock(m_mutex);
	while (!m_stopping) {
		m_failed = false;
		lock.unlock();

		// Even connect_async can spend time resolving the broker hostname.
		// Let Mosquitto generate a unique client ID for this clean session.
		std::unique_ptr<mosquitto, decltype(&mosquitto_destroy)> client(
			mosquitto_new(nullptr, true, this), mosquitto_destroy);
		if (!client) {
			CLog::logError("MQTT: failed to create client");
			return;
		}

		if (m_remoteEnabled) {
			mosquitto_message_callback_set(client.get(), onMessage);
			mosquitto_subscribe_callback_set(client.get(), onSubscribe);
		}
		mosquitto_publish_callback_set(client.get(), onPublish);
		mosquitto_connect_callback_set(client.get(), onConnect);
		mosquitto_disconnect_callback_set(client.get(), onDisconnect);
		int rc = MOSQ_ERR_SUCCESS;
		if (m_config.authenticate)
			rc = mosquitto_username_pw_set(client.get(), m_config.username.c_str(), m_config.password.c_str());
		if (rc == MOSQ_ERR_SUCCESS)
			rc = mosquitto_connect_async(client.get(), m_config.address.c_str(), m_config.port, m_config.keepalive);
		if (rc == MOSQ_ERR_SUCCESS)
			rc = mosquitto_loop_start(client.get());

		if (rc == MOSQ_ERR_SUCCESS) {
			lock.lock();
			bool timedOut = !m_changed.wait_for(lock, MQTT_CONNECT_TIMEOUT, [this] {
				return m_stopping || m_connected || m_failed;
			});
			if (!timedOut)
				sendPending(client.get(), lock);
			lock.unlock();

			if (timedOut)
				CLog::logWarning("MQTT: timeout waiting for broker acknowledgement");
			// Callbacks also take m_mutex. Never hold it while joining the network loop.
			mosquitto_disconnect(client.get());
			mosquitto_loop_stop(client.get(), false);
		} else {
			CLog::logWarning("MQTT: cannot connect to %s:%u: %s",
				m_config.address.c_str(), m_config.port, mosquitto_strerror(rc));
		}
		client.reset();
		lock.lock();
		// The network loop has stopped. Never replay a previous session's backlog.
		m_connected = false;
		m_pending.clear();
		m_commands.clear();
		m_inFlight = 0U;
		m_changed.wait_for(lock, MQTT_RETRY_DELAY, [this] { return m_stopping; });
	}
}

void CMQTTConnection::onConnect(mosquitto* client, void* context, int result)
{
	auto& self = *static_cast<CMQTTConnection*>(context);
	{
		std::lock_guard lock(self.m_mutex);
		self.m_connected = result == 0;
		if (self.m_connected)
			++self.m_session;
		self.m_failed = result != 0;
	}
	self.m_changed.notify_one();
	if (result == 0) {
		CLog::logInfo("MQTT: connected to %s:%u", self.m_config.address.c_str(), self.m_config.port);
		if (self.m_remoteEnabled) {
			const auto topic = self.m_config.name + "/command";
			const int rc = mosquitto_subscribe(client, nullptr, topic.c_str(), 2);
			if (rc != MOSQ_ERR_SUCCESS)
				CLog::logWarning("MQTT: cannot subscribe to %s: %s", topic.c_str(), mosquitto_strerror(rc));
		}
	} else
		CLog::logWarning("MQTT: broker rejected connection: %s", mosquitto_connack_string(result));
}

void CMQTTConnection::onDisconnect(mosquitto*, void* context, int result)
{
	auto& self = *static_cast<CMQTTConnection*>(context);
	{
		std::lock_guard lock(self.m_mutex);
		self.m_connected = false;
		self.m_commands.clear();
		self.m_failed = true;
	}
	self.m_changed.notify_one();
	self.m_drained.notify_all();
	if (result != 0)
		CLog::logWarning("MQTT: disconnected from %s:%u: %s", self.m_config.address.c_str(), self.m_config.port, mosquitto_strerror(result));
}
#endif
