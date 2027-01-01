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

#include "IPAddress.h"

class CIPEndpoint {
public:
	CIPEndpoint() = default;
	CIPEndpoint(const CIPAddress& address, uint16_t port) :
		m_address(address), m_port(port) {}

	const CIPAddress& getAddress() const { return m_address; }
	uint16_t getPort() const { return m_port; }
	void setPort(uint16_t port) { m_port = port; }

	std::string toString() const {
		if (!m_address.isValid())
			return {};
		auto host = m_address.toString();
		return (m_address.isIPv6() ? "[" + host + "]" : host) + ":" + std::to_string(m_port);
	}

	bool operator==(const CIPEndpoint& other) const {
		return m_port == other.m_port && m_address == other.m_address;
	}
	bool operator!=(const CIPEndpoint& other) const { return !(*this == other); }

private:
	CIPAddress m_address;
	uint16_t m_port{0U}; // Host byte order
};
