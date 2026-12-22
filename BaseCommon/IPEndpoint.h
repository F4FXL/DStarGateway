// SPDX-License-Identifier: GPL-2.0-or-later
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
