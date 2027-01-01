/*
 *   Copyright (c) 2021-2026 by Geoffrey Merck F4FXL / KC3FRA
 *   Copyright (C) 2009-2011,2013,2015,2016,2020 by Jonathan Naylor G4KLX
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
#include "IPSelection.h"
#include <vector>

class CNetUtils
{
public:
    // Best effort, before bind. Explicit local addresses are never overridden.
    static void preferPublicIPv6(int fd, const CIPAddress& local);
    static bool isUsableDestination(const CIPAddress& address);
    // Check local UDP routing and source selection only. No datagram is sent.
    static bool hasRoute(const CIPAddress& destination, const CIPAddress& localAddress);
    // For new UDP destinations only. Keep the directory and live streams independent of routing.
    static CIPAddress selectUDPAddress(const std::vector<CIPAddress>& addresses, unsigned char flags, const CIPAddress& local6);
    static unsigned char bindFamilies(const CIPAddress& local4, const CIPAddress& local6);
    // Keep resolver order within each family. Return an invalid address if none is usable.
    static CIPAddress selectAddress(const std::vector<CIPAddress>& addresses, unsigned char flags);
    static CIPAddress selectAddress(const CIPAddress& address4, const CIPAddress& address6, unsigned char flags);
};
