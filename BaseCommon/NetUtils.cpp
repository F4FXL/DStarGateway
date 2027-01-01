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
#include "AsioAddress.h"
#include "Log.h"

#include <boost/asio/ip/udp.hpp>
#include <boost/asio/ip/v6_only.hpp>

#include <cerrno>
#include <cstring>
#include <sys/socket.h>
#include <netinet/in.h>
#if defined(__linux__) && !defined(IPV6_PREFER_SRC_PUBLIC) && __has_include(<linux/in6.h>)
#include <linux/in6.h>
#endif

void CNetUtils::preferPublicIPv6(int fd, const CIPAddress& local)
{
#if defined(IPV6_ADDR_PREFERENCES) && defined(IPV6_PREFER_SRC_PUBLIC)
    static const CIPAddress any6("::");
    if (local != any6)
        return;

    // RFC 5014. Keep IRC and UDP on non-temporary sources across privacy rotations.
    const int preference = IPV6_PREFER_SRC_PUBLIC;
    if (::setsockopt(fd, IPPROTO_IPV6, IPV6_ADDR_PREFERENCES, &preference, sizeof(preference)) != 0) {
        const int error = errno;
        CLog::logWarning("Cannot prefer a non-temporary IPv6 source (%s), using system policy", std::strerror(error));
    }
#else
    (void)fd;
    (void)local;
#endif
}

bool CNetUtils::isUsableDestination(const CIPAddress& address)
{
    static const CIPAddress any4("0.0.0.0"), any6("::"), broadcast("255.255.255.255");
    return address.isValid() && address != any4 && address != any6 && address != broadcast;
}

bool CNetUtils::hasRoute(const CIPAddress& destination, const CIPAddress& localAddress)
{
    if (!isUsableDestination(destination) || destination.getFamily() != localAddress.getFamily())
        return false;

    using boost::asio::ip::udp;
    boost::asio::io_context context;
    udp::socket probe(context);
    boost::system::error_code ec;
    const udp::endpoint local(CAsioAddress::toNative(localAddress), 0U);
    probe.open(local.protocol(), ec);
    if (ec)
        return false;

    if (localAddress.isIPv6()) {
        probe.set_option(boost::asio::ip::v6_only(true), ec);
        if (ec)
            return false;
        preferPublicIPv6(probe.native_handle(), localAddress);
    }

    probe.bind(local, ec);
    if (ec)
        return false;

    // UDP connect asks the kernel for a route without contacting a service.
    // Use the discard port as a placeholder for this address-only check.
    probe.connect(udp::endpoint(CAsioAddress::toNative(destination), 9U), ec);
    return !ec;
}

CIPAddress CNetUtils::selectUDPAddress(const std::vector<CIPAddress>& addresses, unsigned char flags, const CIPAddress& local6)
{
    // Do not probe IPv6 when IPv4 is already the preferred usable candidate.
    const auto address4 = selectAddress(addresses, flags & IPS_IPV4);
    if (address4.isValid() && !(flags & IPS_PREFER_IPV6))
        return address4;

    if ((flags & IPS_IPV6) && local6.isIPv6()) {
        for (const auto& address : addresses) {
            if (address.isIPv6() && hasRoute(address, local6))
                return address;
        }
    }

    return address4;
}

unsigned char CNetUtils::bindFamilies(const CIPAddress& local4, const CIPAddress& local6)
{
    unsigned char flags = IPS_NONE;
    if (local4.isIPv4())
        flags |= IPS_IPV4;
    if (local6.isIPv6())
        flags |= IPS_IPV6;
    return flags;
}

CIPAddress CNetUtils::selectAddress(const std::vector<CIPAddress>& addresses, unsigned char flags)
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

CIPAddress CNetUtils::selectAddress(const CIPAddress& address4, const CIPAddress& address6, unsigned char flags)
{
    const bool use4 = (flags & IPS_IPV4) && address4.isIPv4() && isUsableDestination(address4);
    const bool use6 = (flags & IPS_IPV6) && address6.isIPv6() && isUsableDestination(address6);
    if (use6 && ((flags & IPS_PREFER_IPV6) || !use4))
        return address6;
    return use4 ? address4 : CIPAddress();
}
