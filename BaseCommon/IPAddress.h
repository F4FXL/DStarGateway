// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once

#include <array>
#include <cstdint>
#include <string>
#include <vector>

class CIPAddress {
public:
	CIPAddress() = default;
	// Numeric literals only. An invalid literal produces an invalid address.
	explicit CIPAddress(const std::string& literal);

	// Synchronous DNS lookup. Keep all distinct candidates in resolver order.
	static std::vector<CIPAddress> resolve(const std::string& host);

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
	enum class Family : uint8_t { Invalid, IPv4, IPv6 };
	std::array<uint8_t, 16> m_bytes{};
	uint32_t m_scope{0U};
	Family m_family{Family::Invalid};
};
