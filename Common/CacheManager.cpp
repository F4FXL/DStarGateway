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

bool CCacheManager::updateAddress(const std::string& gateway, const CIPAddresses& addresses, DSTAR_PROTOCOL protocol, bool addrLock, bool protoLock)
{
	// Announcements may update either family or both in one reply.
	if (addresses.empty())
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

	if (addresses.getAddress4().isValid())
		address4 = addresses.getAddress4();
	if (addresses.getAddress6().isValid())
		address6 = addresses.getAddress6();

	m_gatewayCache.update(gateway, address4, address6, protocol, addrLock, protoLock);
	return true;
}

bool CCacheManager::updateHost(const std::string& gateway, const std::vector<CIPAddress>& addresses, DSTAR_PROTOCOL protocol, bool addrLock)
{
	// A host refresh replaces both families, including a removed A or AAAA record.
	const CIPAddresses host(addresses);
	std::lock_guard<std::mutex> lock(mux);
	const auto* record = m_gatewayCache.find(gateway);
	if ((record != nullptr && record->isLocked()) || host.empty())
		return false;
	m_gatewayCache.update(gateway, host.getAddress4(), host.getAddress6(), protocol, addrLock, true);
	return true;
}

CUserData* CCacheManager::findUser(const std::string& user)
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
	return new CUserData(user, ur->getRepeater(), CGatewayData(*gr));
}

CGatewayData* CCacheManager::findGateway(const std::string& gateway)
{
	std::lock_guard<std::mutex> lock(mux);
	const auto* gr = m_gatewayCache.find(gateway);
	if (gr == nullptr)
		return nullptr;
	return new CGatewayData(*gr);
}

CRepeaterData* CCacheManager::findRepeater(const std::string& repeater)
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
	return new CRepeaterData(repeater, CGatewayData(*gr));
}

void CCacheManager::updateUser(const std::string& user, const std::string& repeater, const std::string& gateway, const CIPAddresses& addresses, const std::string& timestamp, DSTAR_PROTOCOL protocol, bool addrLock, bool protoLock)
{
	std::lock_guard<std::mutex> lock(mux);
	if (!updateAddress(gateway, addresses, protocol, addrLock, protoLock))
		return;
	std::string repeater7 = repeater.substr(0, LONG_CALLSIGN_LENGTH - 1U);
	std::string gateway7  = gateway.substr(0, LONG_CALLSIGN_LENGTH - 1U);

	m_userCache.update(user, repeater, timestamp);

	// Only store non-standard repeater-gateway pairs
	if (repeater7.compare(gateway7))
		m_repeaterCache.update(repeater, gateway);
}

void CCacheManager::updateRepeater(const std::string& repeater, const std::string& gateway, const CIPAddresses& addresses, DSTAR_PROTOCOL protocol, bool addrLock, bool protoLock)
{
	std::lock_guard<std::mutex> lock(mux);
	if (!updateAddress(gateway, addresses, protocol, addrLock, protoLock))
		return;
	std::string repeater7 = repeater.substr(0, LONG_CALLSIGN_LENGTH - 1U);
	std::string gateway7  = gateway.substr(0, LONG_CALLSIGN_LENGTH - 1U);

	// Only store non-standard repeater-gateway pairs
	if (repeater7.compare(gateway7))
		m_repeaterCache.update(repeater, gateway);
}

void CCacheManager::updateGateway(const std::string& gateway, const CIPAddresses& addresses, DSTAR_PROTOCOL protocol, bool addrLock, bool protoLock)
{
	std::lock_guard<std::mutex> lock(mux);
	updateAddress(gateway, addresses, protocol, addrLock, protoLock);
}
