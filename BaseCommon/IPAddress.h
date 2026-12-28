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

#include <array>
#include <cstdint>
#include <string>
#include <vector>

class CIPAddress {
public:
	enum class Family : unsigned char { Invalid, IPv4, IPv6 };

	CIPAddress() = default;
	// Numeric literals only. An invalid literal produces an invalid address.
	explicit CIPAddress(const std::string& literal);

	// Synchronous DNS lookup. Keep all distinct candidates in resolver order.
	static std::vector<CIPAddress> resolve(const std::string& host);
	static std::vector<CIPAddress> resolve(const std::string& host, Family family);

	Family getFamily() const { return m_family; }
	bool isIPv4() const { return m_family == Family::IPv4; }
	bool isIPv6() const { return m_family == Family::IPv6; }
	bool isValid() const { return m_family != Family::Invalid; }
	bool isLoopback() const;
	std::string toString() const;

	bool operator==(const CIPAddress& other) const {
		return m_family == other.m_family && m_bytes == other.m_bytes && m_scope == other.m_scope;
	}
	bool operator!=(const CIPAddress& other) const { return !(*this == other); }

private:
	friend class CAsioAddress;
	std::array<unsigned char, 16> m_bytes{};
	uint32_t m_scope{0U};
	Family m_family{Family::Invalid};
};
