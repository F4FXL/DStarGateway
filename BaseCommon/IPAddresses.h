/*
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

#pragma once

#include "NetUtils.h"

// At most one usable destination per family. No local routing policy.
class CIPAddresses {
public:
	CIPAddresses() = default;
	explicit CIPAddresses(const std::string& literal) { add(CIPAddress(literal)); }

	explicit CIPAddresses(const std::vector<CIPAddress>& candidates) :
	m_address4(CNetUtils::selectAddress(candidates, IPS_IPV4)),
	m_address6(CNetUtils::selectAddress(candidates, IPS_IPV6))
	{
	}

	void add(const CIPAddress& address)
	{
		if (!CNetUtils::isUsableDestination(address))
			return;
		if (address.isIPv4())
			m_address4 = address;
		else
			m_address6 = address;
	}

	std::string toString() const
	{
		if (!m_address4.isValid())
			return m_address6.toString();
		if (!m_address6.isValid())
			return m_address4.toString();
		return m_address4.toString() + " " + m_address6.toString();
	}

	bool empty() const { return !m_address4.isValid() && !m_address6.isValid(); }
	const CIPAddress& getAddress4() const { return m_address4; }
	const CIPAddress& getAddress6() const { return m_address6; }

private:
	CIPAddress m_address4;
	CIPAddress m_address6;
};
