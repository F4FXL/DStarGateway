/*
 *   Copyright (C) 2012,2013,2015 by Jonathan Naylor G4KLX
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

#ifndef	DPlusAuthenticator_H
#define	DPlusAuthenticator_H

#include "Thread.h"
#include "CacheManager.h"
#include "Timer.h"

#include <atomic>

class CDPlusAuthenticator : public CThread {
public:
	CDPlusAuthenticator(const std::string& loginCallsign, const std::string& gatewayCallsign, const std::string& address4, const std::string& address6, bool preferIPv6, CCacheManager* cache);
	virtual ~CDPlusAuthenticator();

	virtual void  start();

	virtual void* Entry();

	virtual void stop();

protected:
	bool authenticate(const std::string& hostname, unsigned int port);
	bool poll(const std::string& hostname, unsigned int port, unsigned char id);

private:
	std::string       m_loginCallsign;
	std::string       m_address4;
	std::string       m_address6;
	bool              m_preferIPv6;
	CCacheManager*    m_cache;
	CTimer            m_timer;
	std::atomic<bool> m_killed;
};

#endif
