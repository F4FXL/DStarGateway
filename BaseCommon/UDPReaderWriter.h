/*
 *   Copyright (C) 2009-2011,2013 by Jonathan Naylor G4KLX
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

#pragma once

#include <string>
#include <memory>
#include <vector>
#include "IPEndpoint.h"
#include "IPSelection.h"

class CUDPReaderWriter {
public:
	CUDPReaderWriter(const std::string& address, unsigned int port);
	// An empty address disables that family. At least one address is required.
	CUDPReaderWriter(const std::string& address4, const std::string& address6, unsigned int port);
	// Separate ports. Zero requests an ephemeral port independently for that family.
	CUDPReaderWriter(const std::string& address4, const std::string& address6, unsigned int port4, unsigned int port6);
	CUDPReaderWriter();
	~CUDPReaderWriter();

	// The single-address constructor treats an empty address as 0.0.0.0.
	bool open();
	// Keep IPv4 only when the requested IPv6 address or family is unavailable.
	bool openWithIPv4Fallback(IPV6_SOURCE_PREFERENCE source = IPV6_SOURCE_DEFAULT);
	bool isIPv4Open() const;
	bool isIPv6Open() const;
	unsigned char getIPFamilies() const;
	// Probe local routing without connecting the listening socket or sending data.
	bool hasRoute(const CIPAddress& destination) const;
	// Restrict the caller's selection to open sockets and check IPv6 routing.
	CIPAddress selectAddress(const std::vector<CIPAddress>& addresses, unsigned char flags) const;
	void close();
	// Primary port (IPv4 when both are configured), or its request before binding.
	unsigned int getPort() const;
	// Effective port, or zero when the requested family is closed.
	unsigned int getPort(CIPAddress::Family family) const;

	// Non-blocking: positive byte count, zero when idle, -1 on error.
	int read(unsigned char* buffer, unsigned int length, CIPEndpoint& sender);
	bool write(const unsigned char* buffer, unsigned int length, const CIPEndpoint& destination);

private:
	bool openSockets(bool allowFallback, IPV6_SOURCE_PREFERENCE source);
	class CImpl;
	std::unique_ptr<CImpl> m_impl;
};
