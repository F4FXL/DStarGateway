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

#include "NetUtils.h"

bool CNetUtils::isUsableDestination(const CIPAddress& address)
{
    static const CIPAddress any4("0.0.0.0"), any6("::"), broadcast("255.255.255.255");
    return address.isValid() && address != any4 && address != any6 && address != broadcast;
}

uint8_t CNetUtils::bindFamilies(const CIPAddress& local4, const CIPAddress& local6)
{
    uint8_t flags = IPS_NONE;
    if (local4.isIPv4())
        flags |= IPS_IPV4;
    if (local6.isIPv6())
        flags |= IPS_IPV6;
    return flags;
}

CIPAddress CNetUtils::selectAddress(const std::vector<CIPAddress>& addresses, uint8_t flags)
{
    const auto preferred = (flags & IPS_PREFER_IPV6)
        ? CIPAddress::Family::IPv6 : CIPAddress::Family::IPv4;
    CIPAddress fallback;
    for (const auto& address : addresses) {
        if (!isUsableDestination(address))
            continue;
        const auto family = address.isIPv6() ? IPS_IPV6 : IPS_IPV4;
        if (!(flags & family))
            continue;
        if (address.getFamily() == preferred)
            return address;
        if (!fallback.isValid())
            fallback = address;
    }
    return fallback;
}

CIPAddress CNetUtils::selectAddress(const CIPAddress& address4, const CIPAddress& address6, uint8_t flags)
{
    const bool use4 = (flags & IPS_IPV4) && address4.isIPv4() && isUsableDestination(address4);
    const bool use6 = (flags & IPS_IPV6) && address6.isIPv6() && isUsableDestination(address6);
    if (use6 && ((flags & IPS_PREFER_IPV6) || !use4))
        return address6;
    return use4 ? address4 : CIPAddress();
}
