/*
 *   Copyright (C) 2010,2011,2012 by Jonathan Naylor G4KLX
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

#include "CacheManager.h"
#include "NetUtils.h"
#include "DStarDefines.h"

CCacheManager::CCacheManager() :
m_userCache(),
m_gatewayCache(),
m_repeaterCache()
{
}

CCacheManager::~CCacheManager()
{
}

void CCacheManager::setNetwork(bool ipv4, bool ipv6, bool preferIPv6)
{
	std::lock_guard<std::mutex> lock(mux);
	m_ipv4 = ipv4;
	m_ipv6 = ipv6;
	m_preferIPv6 = preferIPv6;
	m_ipv6Disabled.clear();
}

void CCacheManager::disableIPv6(DSTAR_PROTOCOL protocol)
{
	std::lock_guard<std::mutex> lock(mux);
	m_ipv6Disabled.insert(protocol);
}

CIPAddress CCacheManager::selectAddress(const CIPAddress& address4, const CIPAddress& address6, DSTAR_PROTOCOL protocol) const
{
	const bool use4 = m_ipv4 && address4.isIPv4();
	const bool use6 = m_ipv6 && !m_ipv6Disabled.count(protocol) && address6.isIPv6();
	if (use6 && (m_preferIPv6 || !use4))
		return address6;
	return use4 ? address4 : CIPAddress();
}

bool CCacheManager::updateAddress(const std::string& gateway, const CIPAddress& address, DSTAR_PROTOCOL protocol, bool addrLock, bool protoLock)
{
	// An announcement updates just one family. Validate it before reusing the other.
	if (!CNetUtils::isUsableDestination(address) || !(address.isIPv4() ? m_ipv4 : m_ipv6))
		return false;

	CIPAddress address4, address6;
	const auto* record = m_gatewayCache.find(gateway);
	// A directory announcement cannot change a protocol locked by the Hosts file.
	if (!addrLock && record != nullptr) {
		const bool protocolChanged = !record->isProtocolLocked() &&
									record->getProtocol() != protocol;

		if (!protocolChanged) {
			address4 = record->getAddress4();
			address6 = record->getAddress6();
		}
	}
	
	if (address.isIPv4())
		address4 = address;
	else
		address6 = address;

	m_gatewayCache.update(gateway, address4, address6, protocol, addrLock, protoLock);
	return true;
}

bool CCacheManager::updateHost(const std::string& gateway, const std::vector<CIPAddress>& addresses, DSTAR_PROTOCOL protocol, bool addrLock)
{
	// A host refresh replaces both families, including a removed A or AAAA record.
	const auto address4 = CNetUtils::selectAddress(addresses, IPS_IPV4);
	const auto address6 = CNetUtils::selectAddress(addresses, IPS_IPV6);
	std::lock_guard<std::mutex> lock(mux);
	const auto* record = m_gatewayCache.find(gateway);
	if ((record != nullptr && record->isLocked()) || !selectAddress(address4, address6, protocol).isValid())
		return false;
	m_gatewayCache.update(gateway, address4, address6, protocol, addrLock, true);
	return true;
}

CUserData* CCacheManager::findUser(const std::string& user, DSTAR_PROTOCOL via)
{
	std::lock_guard<std::mutex> lock(mux);
	const auto* ur = m_userCache.find(user);
	if (ur == nullptr)
		return nullptr;

	std::string gateway = ur->getRepeater();
	const auto* rr = m_repeaterCache.find(gateway);
	if (rr == nullptr) {
		gateway.resize(LONG_CALLSIGN_LENGTH - 1U, ' ');
		gateway.push_back('G');
	} else {
		gateway = rr->getGateway();
	}

	const auto* gr = m_gatewayCache.find(gateway);
	if (gr == nullptr)
		return nullptr;
	const auto address = selectAddress(gr->getAddress4(), gr->getAddress6(), via == DP_UNKNOWN ? gr->getProtocol() : via);
	return address.isValid() ? new CUserData(user, ur->getRepeater(), gateway, address) : nullptr;
}

CGatewayData* CCacheManager::findGateway(const std::string& gateway)
{
	std::lock_guard<std::mutex> lock(mux);
	const auto* gr = m_gatewayCache.find(gateway);
	if (gr == nullptr)
		return nullptr;
	const auto address = selectAddress(gr->getAddress4(), gr->getAddress6(), gr->getProtocol());
	return address.isValid() ? new CGatewayData(gateway, address, gr->getProtocol()) : nullptr;
}

CRepeaterData* CCacheManager::findRepeater(const std::string& repeater, DSTAR_PROTOCOL via)
{
	std::lock_guard<std::mutex> lock(mux);
	const auto* rr = m_repeaterCache.find(repeater);
	std::string gateway = repeater;
	if (rr == nullptr) {
		gateway.resize(LONG_CALLSIGN_LENGTH - 1U, ' ');
		gateway.push_back('G');
	} else {
		gateway = rr->getGateway();
	}

	const auto* gr = m_gatewayCache.find(gateway);
	if (gr == nullptr)
		return nullptr;
	const auto address = selectAddress(gr->getAddress4(), gr->getAddress6(), via == DP_UNKNOWN ? gr->getProtocol() : via);
	return address.isValid() ? new CRepeaterData(repeater, gateway, address, gr->getProtocol()) : nullptr;
}

void CCacheManager::updateUser(const std::string& user, const std::string& repeater, const std::string& gateway, const std::string& address, const std::string& timestamp, DSTAR_PROTOCOL protocol, bool addrLock, bool protoLock)
{
	std::lock_guard<std::mutex> lock(mux);
	if (!updateAddress(gateway, CIPAddress(address), protocol, addrLock, protoLock))
		return;
	std::string repeater7 = repeater.substr(0, LONG_CALLSIGN_LENGTH - 1U);
	std::string gateway7  = gateway.substr(0, LONG_CALLSIGN_LENGTH - 1U);

	m_userCache.update(user, repeater, timestamp);

	// Only store non-standard repeater-gateway pairs
	if (repeater7.compare(gateway7))
		m_repeaterCache.update(repeater, gateway);
}

void CCacheManager::updateRepeater(const std::string& repeater, const std::string& gateway, const std::string& address, DSTAR_PROTOCOL protocol, bool addrLock, bool protoLock)
{
	std::lock_guard<std::mutex> lock(mux);
	if (!updateAddress(gateway, CIPAddress(address), protocol, addrLock, protoLock))
		return;
	std::string repeater7 = repeater.substr(0, LONG_CALLSIGN_LENGTH - 1U);
	std::string gateway7  = gateway.substr(0, LONG_CALLSIGN_LENGTH - 1U);

	// Only store non-standard repeater-gateway pairs
	if (repeater7.compare(gateway7))
		m_repeaterCache.update(repeater, gateway);
}

void CCacheManager::updateGateway(const std::string& gateway, const std::string& address, DSTAR_PROTOCOL protocol, bool addrLock, bool protoLock)
{
	std::lock_guard<std::mutex> lock(mux);
	updateAddress(gateway, CIPAddress(address), protocol, addrLock, protoLock);
}
