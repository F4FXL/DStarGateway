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

#include "DStarDefines.h"
#include "IPEndpoint.h"
#include "NetUtils.h"

class CG2Destination {
public:
	CG2Destination() = delete;

	static uint16_t getPort(const CIPAddress& address)
	{
		switch (address.getFamily()) {
			case CIPAddress::Family::IPv4: return G2_DV_PORT_IPV4;
			case CIPAddress::Family::IPv6: return G2_DV_PORT_IPV6;
			default: return 0U;
		}
	}

	static CIPEndpoint fromAddress(const CIPAddress& address)
	{
		return CNetUtils::isUsableDestination(address) ? CIPEndpoint(address, getPort(address)) : CIPEndpoint();
	}

	// Text and voice transmitters only send to the local gateway.
	static CIPEndpoint local()
	{
		return fromAddress(CIPAddress("127.0.0.1"));
	}

	// Keep IPv4 first for existing dual-stack names. Never duplicate a transmission.
	static CIPEndpoint resolve(const std::string& host)
	{
		const auto address = CNetUtils::selectAddress(CIPAddress::resolve(host), IPS_DUAL_PREFER_IPV4);
		return fromAddress(address);
	}

	static const char* bindAddress(const CIPEndpoint& destination)
	{
		return destination.getAddress().isIPv6() ? "::" : "0.0.0.0";
	}
};
