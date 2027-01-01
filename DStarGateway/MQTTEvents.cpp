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

#include "MQTTEvents.h"

#ifdef USE_MQTT
#include "StringUtils.h"
#include <chrono>
#include <ctime>
#include <nlohmann/json.hpp>

CMQTTEvents::CMQTTEvents(CMQTTConnection& connection) :
m_connection(connection)
{
}

std::string CMQTTEvents::timestamp()
{
	const auto now = std::chrono::system_clock::now();
	const auto seconds = std::chrono::floor<std::chrono::seconds>(now);
	const auto millis = std::chrono::duration_cast<std::chrono::milliseconds>(now - seconds);
	const auto time = std::chrono::system_clock::to_time_t(seconds);
	std::tm utc{};
	gmtime_r(&time, &utc);
	char buffer[32];
	std::strftime(buffer, sizeof(buffer), "%Y-%m-%dT%H:%M:%S", &utc);
	return CStringUtils::string_format("%s.%03uZ", buffer, static_cast<unsigned int>(millis.count()));
}

std::string CMQTTEvents::statusMessage(const std::string& message)
{
	return nlohmann::json{{"status", {{"timestamp", timestamp()}, {"message", message}}}}.dump();
}

std::string CMQTTEvents::moduleTopic(const std::string& repeater)
{
	std::string callsign = repeater.substr(0, repeater.size() - 1U);
	callsign.erase(callsign.find_last_not_of(' ') + 1U);
	return "json/" + callsign + "/" + repeater.back();
}

const char* CMQTTEvents::protocol(LINK_STATUS status)
{
	switch (status) {
	case LS_LINKING_DEXTRA:
	case LS_LINKED_DEXTRA:   return "dextra";
	case LS_LINKING_DPLUS:
	case LS_LINKED_DPLUS:    return "dplus";
	case LS_LINKING_DCS:
	case LS_LINKED_DCS:      return "dcs";
	case LS_LINKING_LOOPBACK:
	case LS_LINKED_LOOPBACK: return "loopback";
	default:                 return nullptr;
	}
}

void CMQTTEvents::onLinkEvent(const std::string& repeater, LinkEvent event,
                              LINK_STATUS status, const std::string& reflector)
{
	if (repeater.empty())
		return;

	nlohmann::json link{{"timestamp", timestamp()}, {"repeater", repeater}};
	switch (event) {
	case LinkEvent::Idle:
	case LinkEvent::UserUnlink:
	case LinkEvent::TimerUnlink:
		link["action"] = "unlinked";
		link["reason"] = event == LinkEvent::Idle ? "startup" :
		                 event == LinkEvent::UserUnlink ? "user" : "timer";
		break;
	case LinkEvent::Failed:
	case LinkEvent::Refused:
		link["action"] = "failed";
		link["reason"] = event == LinkEvent::Refused ? "refused" : "timer";
		break;
	default:
		const char* name = protocol(status);
		if (name == nullptr)
			return;
		link["protocol"] = name;
		link["reflector"] = reflector;
		// G4KLX uses linking/established even after the reflector has acknowledged.
		link["action"] = event == LinkEvent::Relinking ? "relinking" : "linking";
		switch (event) {
		case LinkEvent::Startup:     link["reason"] = "startup"; break;
		case LinkEvent::User:        link["reason"] = "user"; break;
		case LinkEvent::Timer:       link["reason"] = "timer"; break;
		case LinkEvent::Established: link["reason"] = "established"; break;
		default: break;
		}
	}

	// An idle module must not overwrite another module's event on the shared topic.
	publishLink(moduleTopic(repeater), link, event != LinkEvent::Idle);
}

void CMQTTEvents::onDTGEvent(const std::string& repeater, DTGEvent event, const std::string& network)
{
	if (repeater.empty())
		return;

	nlohmann::json link{{"timestamp", timestamp()}, {"repeater", repeater},
	                    {"protocol", "dtg"}, {"reflector", network}};
	switch (event) {
	case DTGEvent::Startup:
	case DTGEvent::Established:
		link["action"] = "linking";
		link["reason"] = event == DTGEvent::Startup ? "startup" : "established";
		break;
	case DTGEvent::Relinking:
		link["action"] = "relinking";
		break;
	case DTGEvent::Refused:
	case DTGEvent::Closed:
		link["action"] = "failed";
		link["reason"] = event == DTGEvent::Refused ? "refused" : "closed";
		break;
	}

	// The same module can have a reflector and a DTG session at the same time.
	publishLink(moduleTopic(repeater) + "/dtg", link, true);
}

void CMQTTEvents::publishLink(const std::string& topic, const nlohmann::json& link, bool shared)
{
	const auto payload = nlohmann::json{{"link", link}}.dump(-1, ' ', false, nlohmann::json::error_handler_t::replace);
	m_states[topic] = {payload, true};
	if (shared)
		m_states["json"] = {payload, true};
	m_dirty = true;
	process();
}

void CMQTTEvents::process()
{
	const auto session = m_connection.session();
	if (session == 0U || (session == m_session && !m_dirty))
		return;

	if (!m_started) {
		if (!m_connection.publish("json", statusMessage("DStarGateway is starting")))
			return;
		m_started = true;
	}

	// Restore the latest state after an outage, never the history of missed events.
	if (session != m_session) {
		m_session = session;
		for (auto& item : m_states)
			item.second.pending = true;
	}

	m_dirty = false;
	for (auto& item : m_states) {
		if (!item.second.pending)
			continue;
		if (!m_connection.publish(item.first, item.second.payload, true)) {
			m_dirty = true;
			return;
		}
		item.second.pending = false;
	}
}

void CMQTTEvents::stop()
{
	if (m_started && m_connection.publish("json", statusMessage("DStarGateway is stopping")))
		m_connection.flush();
}
#endif
