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
#pragma once

#ifdef USE_MQTT
#include "DStarGatewayConfig.h"
#include <condition_variable>
#include <deque>
#include <mutex>
#include <thread>

struct mosquitto;
struct mosquitto_message;

class CMQTTConnection {
public:
	explicit CMQTTConnection(const TMQTT& config, bool remoteEnabled = false);
	~CMQTTConnection();

	void start();
	void stop();
	bool isConnected() const;
	unsigned int session() const;
	void flush();
	bool readCommand(std::string& command);
	// Queue a publication under the configured prefix. Success means queued, not delivered.
	bool publish(const std::string& topic, std::string payload, bool retain = false);

private:
	struct Publication {
		std::string topic;
		std::string payload;
		bool retain;
	};

	void run();
	void sendPending(mosquitto* client, std::unique_lock<std::mutex>& lock);
	static void onMessage(mosquitto*, void* context, const mosquitto_message* message);
	static void onSubscribe(mosquitto*, void*, int, int count, const int* granted);
	static void onPublish(mosquitto*, void* context, int mid);
	static void onConnect(mosquitto*, void* context, int result);
	static void onDisconnect(mosquitto*, void* context, int result);

	const TMQTT m_config;
	const bool m_remoteEnabled;
	std::thread m_thread;
	mutable std::mutex m_mutex;
	std::condition_variable m_changed;
	std::condition_variable m_drained;
	unsigned int m_session = 0U;
	std::deque<Publication> m_pending;
	std::deque<std::string> m_commands;
	unsigned int m_inFlight = 0U;
	bool m_stopping = false;
	bool m_connected = false;
	bool m_failed = false;
};
#endif
