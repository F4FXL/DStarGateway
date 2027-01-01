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
#include "RemoteHandler.h"
#include "MQTTConnection.h"

class CRemoteMQTTHandler : public CRemoteHandler {
public:
	explicit CRemoteMQTTHandler(CMQTTConnection& connection);
	virtual void process() override;
	std::string processCommand(const std::string& text);

private:
	CMQTTConnection& m_connection;

	std::string callsigns() const;
	std::string repeaterInfo(const std::string& callsign) const;
};
#endif
