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
#include <netdb.h>
#include <sys/time.h>
#include <sys/types.h>
#include <sys/socket.h>
#include <unistd.h>
#include <netinet/in.h>
#include <arpa/inet.h>
#include <errno.h>


#include <memory>
#include <optional>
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

	// The legacy single-address constructor treats an empty address as 0.0.0.0.
	bool open();
	// Keep IPv4 only when the requested IPv6 address or family is unavailable.
	bool openWithIPv4Fallback();
	bool isIPv4Open() const;
	bool isIPv6Open() const;
	uint8_t getIPFamilies() const;
	// Bind both families on the same port, or leave both closed.
	bool openDualStack(const CIPAddress& localIPv6);
	void close();
	// Legacy primary port (IPv4 when both are configured), or its request before binding.
	unsigned int getPort() const;
	// Effective port, or zero when the requested family is closed.
	unsigned int getPort(CIPAddress::Family family) const;

	// Non-blocking: positive byte count, zero when idle, -1 on error.
	int read(unsigned char* buffer, unsigned int length, CIPEndpoint& sender);
	bool write(const unsigned char* buffer, unsigned int length, const CIPEndpoint& destination);

	// Compatibility API for handlers still using POSIX addresses.
	static in_addr lookup(const std::string& hostName);
	int read(unsigned char* buffer, unsigned int length, struct sockaddr_storage& addr);
	// IPv4-only decoder: consumes and ignores IPv6 datagrams.
	int read(unsigned char* buffer, unsigned int length, in_addr& address, unsigned int& port);
	bool write(const unsigned char* buffer, unsigned int length, const in_addr& address, unsigned int port);
	bool write(const unsigned char* buffer, unsigned int length, const struct sockaddr_storage& addr);

private:
	bool openSockets(const CIPAddress& secondary, bool allowFallback, std::optional<unsigned int> secondaryPort = std::nullopt);
	class CImpl;
	std::unique_ptr<CImpl> m_impl;
};
