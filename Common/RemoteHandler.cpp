/*
 *   Copyright (C) 2010,2012 by Jonathan Naylor G4KLX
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

#include <cassert>
#include <vector>

#include "RepeaterHandler.h"
#ifdef USE_STARNET
#include "StarNetHandler.h"
#endif
#include "RemoteHandler.h"
#include "DExtraHandler.h"
#include "DPlusHandler.h"
#include "DStarDefines.h"
#include "DCSHandler.h"
#include "Log.h"

bool CRemoteHandler::openUDP(const std::string& password, unsigned int port, const std::string& address4, const std::string& address6)
{
	if (password.empty() || port == 0U)
		return false;

	auto handler = std::make_unique<CRemoteProtocolHandler>(port, address4, address6);
	if (!handler->open())
		return false;

	m_password = password;
	m_handler = std::move(handler);
	CLog::logInfo("Remote control enabled on UDP port %u", port);
	return true;
}

void CRemoteHandler::process()
{
	if (!m_handler)
		return;

	RPH_TYPE type = m_handler->readType();
	switch (type) {
		case RPHT_LOGOUT:
			m_handler->setLoggedIn(false);
			CLog::logInfo("Remote control user has logged out");
			break;
		case RPHT_LOGIN:
			m_random = ::rand();
			m_handler->sendRandom(m_random);
			break;
		case RPHT_HASH: {
				CLog::logTrace("Read Hash %X", m_random);
				bool valid = m_handler->readHash(m_password, m_random);
				if (valid) {
					CLog::logInfo("Remote control user has logged in");
					m_handler->setLoggedIn(true);
					m_handler->sendACK();
				} else {
					CLog::logInfo("Remote control user has failed login authentication");
					m_handler->setLoggedIn(false);
					m_handler->sendNAK("Invalid password");
				}
			}
			break;
		case RPHT_CALLSIGNS:
			sendCallsigns();
			break;
		case RPHT_REPEATER: {
				std::string callsign = m_handler->readRepeater();
				sendRepeater(callsign);
			}
			break;
#ifdef USE_STARNET
		case RPHT_STARNET: {
				std::string callsign = m_handler->readStarNetGroup();
				sendStarNetGroup(callsign);
			}
			break;
#endif
		case RPHT_LINK: {
				std::string callsign, reflector;
				RECONNECT reconnect;
				m_handler->readLink(callsign, reconnect, reflector);
				if (reflector.empty())
					CLog::logInfo("Remote control user requesting link \"%s\" to \"None\" with reconnect %s", callsign.c_str(), reconnectToDisplayString(reconnect).c_str());
				else
					CLog::logInfo("Remote control user requesting link \"%s\" to \"%s\" with reconnect %s", callsign.c_str(), reflector.c_str(), reconnectToDisplayString(reconnect).c_str());
				if (link(callsign, reconnect, reflector))
					m_handler->sendACK();
				else
					m_handler->sendNAK("Invalid repeater callsign");
			}
			break;
		case RPHT_UNLINK: {
				std::string callsign, reflector;
				PROTOCOL protocol;
				m_handler->readUnlink(callsign, protocol, reflector);
				CLog::logInfo("Remote control user requesting unlink \"%s\" from \"%s\" for protocol %d", callsign.c_str(), reflector.c_str(), int(protocol));
				if (unlink(callsign, protocol, reflector))
					m_handler->sendACK();
				else
					m_handler->sendNAK("Invalid repeater callsign");
			}
			break;
		case RPHT_LINKSCR: {
				std::string callsign, reflector;
				RECONNECT reconnect;
				m_handler->readLinkScr(callsign, reconnect, reflector);
				if (reflector.empty())
					CLog::logInfo("Remote control user requesting link \"%s\" to \"None\" with reconnect %s from localhost", callsign.c_str(), reconnectToDisplayString(reconnect).c_str());
				else
					CLog::logInfo("Remote control user requesting link \"%s\" to \"%s\" with reconnect %s from localhost", callsign.c_str(), reflector.c_str(), reconnectToDisplayString(reconnect).c_str());
				if (!link(callsign, reconnect, reflector))
					m_handler->sendNAK("Invalid repeater callsign");
			}
			break;
#ifdef USE_STARNET
		case RPHT_LOGOFF: {
				std::string callsign, user;
				m_handler->readLogoff(callsign, user);
				CLog::logInfo("Remote control user has logged off \"%s\" from \"%s\"", user.c_str(), callsign.c_str());
				logoff(callsign, user);
			}
			break;
#endif
		default:
			break;
	}
}

void CRemoteHandler::close()
{
	if (m_handler) {
		m_handler->close();
		m_handler.reset();
	}
}

std::vector<std::string> CRemoteHandler::getCallsigns() const
{
	return CRepeaterHandler::listDVRepeaters();
}

void CRemoteHandler::sendCallsigns()
{
	const auto repeaters = getCallsigns();
#if USE_STARNET
	std::vector<std::string>  starNets  = CStarNetHandler::listStarNets();
#else
	std::vector<std::string>  starNets;
#endif

	m_handler->sendCallsigns(repeaters, starNets);
}

void CRemoteHandler::sendRepeater(const std::string& callsign)
{
	const auto data = getRepeaterInfo(callsign);
	if (data)
		m_handler->sendRepeater(*data);
	else
		m_handler->sendNAK("Invalid repeater callsign");
}

std::unique_ptr<CRemoteRepeaterData> CRemoteHandler::getRepeaterInfo(const std::string& callsign) const
{
	auto* repeater = CRepeaterHandler::findDVRepeater(callsign);
	if (repeater == nullptr) {
		CLog::logInfo("Remote requesting invalid repeater \"%s\"", callsign.c_str());
		return nullptr;
	}

	std::unique_ptr<CRemoteRepeaterData> data(repeater->getInfo());
	if (data) {
		CDExtraHandler::getInfo(repeater, *data);
		CDPlusHandler::getInfo(repeater, *data);
		CDCSHandler::getInfo(repeater, *data);
#ifdef USE_CCS
		CCCSHandler::getInfo(repeater, *data);
#endif
	}
	return data;
}

#ifdef USE_STARNET
void CRemoteHandler::sendStarNetGroup(const std::string& callsign)
{
	CStarNetHandler* starNet = CStarNetHandler::findStarNet(callsign);
	if (starNet == NULL) {
		m_handler->sendNAK("Invalid STARnet Group callsign");
		return;
	}

	CRemoteStarNetGroup* data = starNet->getInfo();
	if (data != NULL)
		m_handler->sendStarNetGroup(*data);

	delete data;
}
#endif

bool CRemoteHandler::link(const std::string& callsign, RECONNECT reconnect, const std::string& reflector)
{
	CRepeaterHandler* repeater = CRepeaterHandler::findDVRepeater(callsign);
	if (repeater == NULL) {
		CLog::logInfo("Remote requesting link for invalid repeater \"%s\"", callsign.c_str());
		return false;
	}

	repeater->link(reconnect, reflector);
	return true;
}

bool CRemoteHandler::unlink(const std::string& callsign, PROTOCOL protocol, const std::string& reflector)
{
	CRepeaterHandler* repeater = CRepeaterHandler::findDVRepeater(callsign);
	if (repeater == NULL) {
		CLog::logInfo("Remote requesting unlink for invalid repeater \"%s\"", callsign.c_str());
		return false;
	}

	repeater->unlink(protocol, reflector);
	return true;
}

#if USE_STARNET
void CRemoteHandler::logoff(const std::string& callsign, const std::string& user)
{
	CStarNetHandler* starNet = CStarNetHandler::findStarNet(callsign);
	if (starNet == NULL) {
		m_handler->sendNAK("Invalid STARnet group callsign");
		return;
	}

	bool res = starNet->logoff(user);
	if (!res)
		m_handler->sendNAK("Invalid STARnet user callsign");
	else
		m_handler->sendACK();
}
#endif
