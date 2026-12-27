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

static constexpr auto MQTT_CONNECT_TIMEOUT = std::chrono::seconds(10);
static constexpr auto MQTT_RETRY_DELAY = std::chrono::seconds(5);

CMQTTConnection::CMQTTConnection(const TMQTT& config) :
m_config(config)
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
				m_changed.wait(lock, [this] { return m_stopping || m_failed; });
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
		m_connected = false;
		m_changed.wait_for(lock, MQTT_RETRY_DELAY, [this] { return m_stopping; });
	}
}

void CMQTTConnection::onConnect(mosquitto*, void* context, int result)
{
	auto& self = *static_cast<CMQTTConnection*>(context);
	{
		std::lock_guard lock(self.m_mutex);
		self.m_connected = result == 0;
		self.m_failed = result != 0;
	}
	self.m_changed.notify_one();
	if (result == 0)
		CLog::logInfo("MQTT: connected to %s:%u", self.m_config.address.c_str(), self.m_config.port);
	else
		CLog::logWarning("MQTT: broker rejected connection: %s", mosquitto_connack_string(result));
}

void CMQTTConnection::onDisconnect(mosquitto*, void* context, int result)
{
	auto& self = *static_cast<CMQTTConnection*>(context);
	{
		std::lock_guard lock(self.m_mutex);
		self.m_connected = false;
		self.m_failed = true;
	}
	self.m_changed.notify_one();
	if (result != 0)
		CLog::logWarning("MQTT: disconnected from %s:%u: %s", self.m_config.address.c_str(), self.m_config.port, mosquitto_strerror(result));
}
#endif
