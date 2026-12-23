/*
 *   Copyright (C) 2010,2011,2012 by Jonathan Naylor G4KLX
 *   Copyright (c) 2017 by Thomas A. Early N7TAE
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

#include "GatewayCache.h"

CGatewayCache::CGatewayCache()
{
}

CGatewayCache::~CGatewayCache()
{
	for (std::unordered_map<std::string, CGatewayRecord *>::iterator it = m_cache.begin(); it != m_cache.end(); ++it)
		delete it->second;
}

CGatewayRecord* CGatewayCache::find(const std::string& gateway)
{
	const auto it = m_cache.find(gateway);
	return it == m_cache.end() ? nullptr : it->second;
}

void CGatewayCache::update(const std::string& gateway, const CIPAddress& address4, const CIPAddress& address6, DSTAR_PROTOCOL protocol, bool addrLock, bool protoLock)
{
	if (!address4.isIPv4() && !address6.isIPv6())
		return;
	auto* rec = find(gateway);
	if (rec == nullptr)
		m_cache[gateway] = new CGatewayRecord(gateway, address4, address6, protocol, addrLock, protoLock);
	else
		rec->setData(address4, address6, protocol, addrLock, protoLock);
}

unsigned int CGatewayCache::getCount() const
{
	return m_cache.size();
}
