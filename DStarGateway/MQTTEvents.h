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
#pragma once

#ifdef USE_MQTT
#include "DTGEvents.h"
#include "LinkEvents.h"
#include "MQTTConnection.h"
#include <map>
#include <nlohmann/json_fwd.hpp>

// Owned and called by the gateway thread. The MQTT worker only handles transport.
class CMQTTEvents : public ILinkEvents, public IDTGEvents {
public:
	explicit CMQTTEvents(CMQTTConnection& connection);
	virtual void onLinkEvent(const std::string& repeater, LinkEvent event,
	                         LINK_STATUS status, const std::string& reflector) override;
	virtual void onDTGEvent(const std::string& repeater, DTGEvent event, const std::string& network) override;
	void process();
	void stop();

private:
	CMQTTConnection& m_connection;
	unsigned int m_session = 0U;
	bool m_started = false;
	bool m_dirty = false;
	struct State {
		std::string payload;
		bool pending;
	};
	std::map<std::string, State> m_states;

	void publishLink(const std::string& topic, const nlohmann::json& link, bool shared);
	static std::string timestamp();
	static std::string statusMessage(const std::string& message);
	static std::string moduleTopic(const std::string& repeater);
	static const char* protocol(LINK_STATUS status);
};
#endif
