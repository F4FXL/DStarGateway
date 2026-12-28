/*
 *   Copyright (C) 2010,2012 by Jonathan Naylor G4KLX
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

#ifndef	RemoteHandler_H
#define	RemoteHandler_H

#include <memory>
#include <string>
#include <vector>

#include "RemoteProtocolHandler.h"
#include "Timer.h"


class CRemoteHandler {
public:
	virtual ~CRemoteHandler() = default;

	bool openUDP(const std::string& password, unsigned int port, const std::string& address4, const std::string& address6);
	virtual void process();
	void close();

protected:
	std::vector<std::string> getCallsigns() const;
	std::unique_ptr<CRemoteRepeaterData> getRepeaterInfo(const std::string& callsign) const;
	bool link(const std::string& callsign, RECONNECT reconnect, const std::string& reflector);
	bool unlink(const std::string& callsign, PROTOCOL protocol, const std::string& reflector);

private:
	std::string m_password;
	std::unique_ptr<CRemoteProtocolHandler> m_handler;
	unsigned int m_random = 0U;

	void sendCallsigns();
	void sendRepeater(const std::string& callsign);
#if USE_STARNET
	void sendStarNetGroup(const std::string& callsign);
	void logoff(const std::string& callsign, const std::string& user);
#endif
};

#endif
