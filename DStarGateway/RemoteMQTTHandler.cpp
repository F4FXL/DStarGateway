/*
 *   Copyright (c) 2026 by Geoffrey Merck F4FXL / KC3FRA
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

#include "RemoteMQTTHandler.h"

#ifdef USE_MQTT
#include "DStarDefines.h"
#include "Log.h"
#include <algorithm>
#include <sstream>
#include <utility>

static const std::pair<const char*, RECONNECT> reconnectModes[] = {
	{"never", RECONNECT_NEVER}, {"fixed", RECONNECT_FIXED},
	{"5", RECONNECT_5MINS}, {"10", RECONNECT_10MINS}, {"15", RECONNECT_15MINS},
	{"20", RECONNECT_20MINS}, {"25", RECONNECT_25MINS}, {"30", RECONNECT_30MINS},
	{"60", RECONNECT_60MINS}, {"90", RECONNECT_90MINS},
	{"120", RECONNECT_120MINS}, {"180", RECONNECT_180MINS}
};

static const std::pair<const char*, PROTOCOL> protocols[] = {
	{"DExtra", PROTO_DEXTRA}, {"D-Plus", PROTO_DPLUS}, {"DCS", PROTO_DCS}
};

static std::string decodeCallsign(std::string text)
{
	if (text.size() > LONG_CALLSIGN_LENGTH || text.find_first_not_of('_') == std::string::npos)
		return "";

	std::replace(text.begin(), text.end(), '_', ' ');
	text.resize(LONG_CALLSIGN_LENGTH, ' ');
	return text;
}

CRemoteMQTTHandler::CRemoteMQTTHandler(CMQTTConnection& connection) :
m_connection(connection)
{
}

void CRemoteMQTTHandler::process()
{
	// Service at most one request per transport on each gateway tick.
	CRemoteHandler::process();
	std::string command;
	if (m_connection.readCommand(command))
		m_connection.publish("response", processCommand(command));
}

std::string CRemoteMQTTHandler::callsigns() const
{
	std::string result = "Callsigns";
	for (auto callsign : getCallsigns()) {
		std::replace(callsign.begin(), callsign.end(), ' ', '_');
		result += " R:" + callsign;
	}
	return result;
}

std::string CRemoteMQTTHandler::repeaterInfo(const std::string& callsign) const
{
	const auto data = getRepeaterInfo(callsign);
	if (!data)
		return "NAK Invalid repeater callsign";

	// G4KLX uses padded fields here, unlike the underscores in Callsigns.
	std::ostringstream result;
	result << "Repeater " << data->getCallsign() << ' '
	       << reconnectToDisplayString(static_cast<RECONNECT>(data->getReconnect())) << ' ' << data->getReflector();
	for (unsigned int i = 0U; i < data->getLinkCount(); ++i) {
		const auto* link = data->getLink(i);
		const char* protocol = "unknown";
		for (const auto& entry : protocols) {
			if (entry.second == link->getProtocol())
				protocol = entry.first;
		}
		result << ' ' << link->getCallsign() << ' ' << protocol << ' ' << link->isLinked()
		       << (link->getDirection() == DIR_INCOMING ? " incoming " : " outgoing ") << link->isDongle();
	}
	return result.str();
}

std::string CRemoteMQTTHandler::processCommand(const std::string& text)
{
	// Reject binary payloads and multiple commands before touching repeater state.
	if (text.find_first_not_of("ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789_-/ \t\r\n") != std::string::npos)
		return "NAK Invalid command received";

	std::istringstream input(text);
	std::string command, module, option, target, extra;
	if (!(input >> command))
		return "NAK No command received";
	if (command == "Callsigns")
		return input >> extra ? "NAK Invalid command received" : callsigns();
	if (command == "Repeater") {
		if (!(input >> module))
			return "NAK No callsign received";
		if (input >> extra)
			return "NAK Invalid command received";
		return repeaterInfo(decodeCallsign(module));
	}

	if (command != "Link" && command != "Unlink")
		return "NAK Invalid command received";
	if (!(input >> module >> option >> target))
		return command == "Link" ? "NAK No callsign and/or reconnect and/or reflector received" :
		                           "NAK No callsign and/or protocol and/or reflector received";
	if (input >> extra)
		return "NAK Invalid command received";

	const auto callsign = decodeCallsign(module);
	// An explicitly blank D-Star destination clears the current link.
	const auto reflector = command == "Link" && target == "________" ?
		std::string(LONG_CALLSIGN_LENGTH, ' ') : decodeCallsign(target);
	if (reflector.empty())
		return "NAK Invalid reflector callsign";

	if (command == "Link") {
		for (const auto& mode : reconnectModes) {
			if (option == mode.first) {
				CLog::logInfo("MQTT: linking %s to %s (%s)", callsign.c_str(), reflector.c_str(), reconnectToDisplayString(mode.second).c_str());
				return link(callsign, mode.second, reflector) ? "ACK" : "NAK Invalid repeater callsign";
			}
		}
		return "NAK Invalid reconnect";
	}

	for (const auto& protocol : protocols) {
		if (option == protocol.first) {
			CLog::logInfo("MQTT: unlinking %s from %s (%s)", callsign.c_str(), reflector.c_str(), option.c_str());
			return unlink(callsign, protocol.second, reflector) ? "ACK" : "NAK Invalid repeater callsign";
		}
	}
	return "NAK Invalid protocol";
}
#endif
