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

#pragma once

#include <string>
#include <mutex>
#include <vector>
#include "IPAddresses.h"

#include "RepeaterCache.h"
#include "GatewayCache.h"
#include "UserCache.h"

class CGatewayData {
public:
	explicit CGatewayData(const CGatewayRecord& record) :
	m_gateway(record.getGateway()),
	m_address4(record.getAddress4()),
	m_address6(record.getAddress6()),
	m_protocol(record.getProtocol())
	{
	}

	const std::string& getGateway() const { return m_gateway; }
	const CIPAddress& getAddress4() const { return m_address4; }
	const CIPAddress& getAddress6() const { return m_address6; }
	DSTAR_PROTOCOL getProtocol() const { return m_protocol; }

private:
	std::string m_gateway;
	CIPAddress m_address4;
	CIPAddress m_address6;
	DSTAR_PROTOCOL m_protocol;
};

class CRepeaterData {
public:
	CRepeaterData(const std::string& repeater, const CGatewayData& gateway) :
	m_repeater(repeater),
	m_gateway(gateway)
	{
	}

	const std::string& getRepeater() const { return m_repeater; }
	const CGatewayData& getGatewayData() const { return m_gateway; }
	const std::string& getGateway() const { return m_gateway.getGateway(); }
	DSTAR_PROTOCOL getProtocol() const { return m_gateway.getProtocol(); }

private:
	std::string m_repeater;
	CGatewayData m_gateway;
};

class CUserData {
public:
	CUserData(const std::string& user, const std::string& repeater, const CGatewayData& gateway) :
	m_user(user),
	m_repeater(repeater),
	m_gateway(gateway)
	{
	}

	const std::string& getUser() const { return m_user; }
	const std::string& getRepeater() const { return m_repeater; }
	const CGatewayData& getGatewayData() const { return m_gateway; }
	const std::string& getGateway() const { return m_gateway.getGateway(); }

private:
	std::string m_user;
	std::string m_repeater;
	CGatewayData m_gateway;
};

class CCacheManager {
public:
	CCacheManager();
	~CCacheManager();

	bool updateHost(const std::string& gateway, const std::vector<CIPAddress>& addresses, DSTAR_PROTOCOL protocol, bool addrLock);

	CUserData*     findUser(const std::string& user);
	CGatewayData*  findGateway(const std::string& gateway);
	CRepeaterData* findRepeater(const std::string& repeater);

	void updateUser(const std::string& user, const std::string& repeater, const std::string& gateway, const CIPAddresses& addresses, const std::string& timeStamp, DSTAR_PROTOCOL protocol, bool addrLock, bool protoLock);
	void updateRepeater(const std::string& repeater, const std::string& gateway, const CIPAddresses& addresses, DSTAR_PROTOCOL protocol, bool addrLock, bool protoLock);
	void updateGateway(const std::string& gateway, const CIPAddresses& addresses, DSTAR_PROTOCOL protocol, bool addrLock, bool protoLock);

private:
	bool updateAddress(const std::string& gateway, const CIPAddresses& addresses, DSTAR_PROTOCOL protocol, bool addrLock, bool protoLock);

	CUserCache     m_userCache;
	CGatewayCache  m_gatewayCache;
	CRepeaterCache m_repeaterCache;
	std::mutex mux;
};
