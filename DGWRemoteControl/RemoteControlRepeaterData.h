/*
 *   Copyright (C) 2011 by Jonathan Naylor G4KLX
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

#ifndef	RemoteControlRepeaterData_H
#define	RemoteControlRepeaterData_H

#include <cstdint>
#include <vector>

#include "RemoteControlLinkData.h"


class CRemoteControlRepeaterData {
public:
	CRemoteControlRepeaterData(const std::string& callsign, int32_t reconnect, const std::string& reflector);
	~CRemoteControlRepeaterData();

	void addLink(const std::string& callsign, int32_t protocol, int32_t linked, int32_t direction, int32_t dongle);

	std::string  getCallsign() const;
	RECONNECT getReconnect() const;
	std::string  getReflector() const;

	unsigned int getLinkCount() const;
	CRemoteControlLinkData * getLink(unsigned int n) const;

private:
	std::string          m_callsign;
	RECONNECT         m_reconnect;
	std::string          m_reflector;
	std::vector<CRemoteControlLinkData *> m_links;
};

#endif
