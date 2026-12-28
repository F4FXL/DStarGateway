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

#include "DTGProtocolHandler.h"
#include <memory>
#include <string>
#include <vector>

class CDTGProtocolHandlerPool {
public:
	CDTGProtocolHandlerPool(const std::string& address4, const std::string& address6, IP_SELECTION selection);

	CDTGProtocolHandler* getHandler(const std::string& module, const std::vector<CIPAddress>& addresses, unsigned int port);
	void release(CDTGProtocolHandler* handler);

private:
	const std::string m_address4;
	const std::string m_address6;
	const IP_SELECTION m_selection;
	std::vector<std::unique_ptr<CDTGProtocolHandler>> m_pool;
};
