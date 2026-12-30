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

#include "DTGProtocolHandlerPool.h"
#include <algorithm>
#include <utility>

CDTGProtocolHandlerPool::CDTGProtocolHandlerPool(const std::string& address4, const std::string& address6, IP_SELECTION selection) :
m_address4(address4),
m_address6(address6),
m_selection(selection)
{
}

CDTGProtocolHandler* CDTGProtocolHandlerPool::getHandler(const std::string& module, const std::vector<CIPAddress>& addresses, unsigned int port)
{
	auto handler = std::make_unique<CDTGProtocolHandler>(module, m_address4, m_address6);
	if (!handler->open(addresses, port, m_selection))
		return nullptr;

	m_pool.push_back(std::move(handler));
	return m_pool.back().get();
}

void CDTGProtocolHandlerPool::release(CDTGProtocolHandler* handler)
{
	const auto it = std::find_if(m_pool.begin(), m_pool.end(),
		[handler](const auto& entry) { return entry.get() == handler; });
	if (it != m_pool.end())
		m_pool.erase(it);
}
