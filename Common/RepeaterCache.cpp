/*
 *   Copyright (C) 2010 by Jonathan Naylor G4KLX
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

#include "RepeaterCache.h"
#include "DStarDefines.h"

CRepeaterCache::CRepeaterCache()
{
}

CRepeaterCache::~CRepeaterCache()
{
	for (std::unordered_map<std::string, CRepeaterRecord *>::iterator it = m_cache.begin(); it != m_cache.end(); ++it)
		delete it->second;
}

CRepeaterRecord* CRepeaterCache::find(const std::string& repeater)
{
	const auto it = m_cache.find(repeater);
	return it == m_cache.end() ? nullptr : it->second;
}

void CRepeaterCache::update(const std::string& repeater, const std::string& gateway)
{
	// Only non-standard gateway assignments need a cache entry.
	const auto it = m_cache.find(repeater);
	if (repeater.compare(0, LONG_CALLSIGN_LENGTH - 1U, gateway, 0, LONG_CALLSIGN_LENGTH - 1U) == 0) {
		if (it != m_cache.end()) {
			delete it->second;
			m_cache.erase(it);
		}
		return;
	}

	if (it == m_cache.end())
		m_cache[repeater] = new CRepeaterRecord(repeater, gateway);
	else
		it->second->setGateway(gateway);
}

unsigned int CRepeaterCache::getCount() const
{
	return m_cache.size();
}
