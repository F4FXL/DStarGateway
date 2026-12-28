/*

CIRCDDBClient - ircDDB client library in C++

Copyright (C) 2010-2011   Michael Dirska, DL1BFF (dl1bff@mdx.de)
Copyright (C) 2011,2012   Jonathan Naylor, G4KLX
Copyright (c) 2021-2026 by Geoffrey Merck F4FXL / KC3FRA

This program is free software: you can redistribute it and/or modify
it under the terms of the GNU General Public License as published by
the Free Software Foundation, either version 2 of the License, or
(at your option) any later version.

This program is distributed in the hope that it will be useful,
but WITHOUT ANY WARRANTY; without even the implied warranty of
MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
GNU General Public License for more details.

You should have received a copy of the GNU General Public License
along with this program.  If not, see <http://www.gnu.org/licenses/>.

*/


#include <stdio.h>

#include "IRCDDBMultiClient.h"
#include "Log.h"

CIRCDDBMultiClient::CIRCDDBMultiClient(const CIRCDDB_Array& clients) :
m_clients()
{
	for (unsigned int i = 0; i < clients.size(); i++)	{
		if (clients[i] != NULL)
			m_clients.push_back(clients[i]);
	}
	m_clients.shrink_to_fit();
}

CIRCDDBMultiClient::~CIRCDDBMultiClient()
{
	for (unsigned int i = 0; i < m_clients.size(); i++) {
		delete m_clients[i];
	}
}

void CIRCDDBMultiClient::setLogIRCDDBTraffic(bool enabled)
{
	for (auto* client : m_clients)
		client->setLogIRCDDBTraffic(enabled);
}

bool CIRCDDBMultiClient::open()
{
	bool result = true;

	for (unsigned int i = 0; i < m_clients.size(); i++) {
		result = m_clients[i]->open() && result;
	}

	if (!result) close();

	return result;
}

void CIRCDDBMultiClient::rptrQTH(const std::string & callsign, double latitude, double longitude, const std::string & desc1, const std::string & desc2, const std::string & infoURL)
{
	for (unsigned int i = 0; i < m_clients.size(); i++) {
		m_clients[i]->rptrQTH(callsign, latitude, longitude, desc1, desc2, infoURL);
	}
}

void CIRCDDBMultiClient::rptrQRG(const std::string & callsign, double txFrequency, double duplexShift, double range, double agl)
{
	for (unsigned int i = 0; i < m_clients.size(); i++) {
		m_clients[i]->rptrQRG(callsign, txFrequency, duplexShift, range, agl);
	}
}

void CIRCDDBMultiClient::kickWatchdog(const std::string & callsign, const std::string & wdInfo)
{
	for (unsigned int i = 0; i < m_clients.size(); i++) {
		m_clients[i]->kickWatchdog(callsign, wdInfo);
	}
}

int CIRCDDBMultiClient::getConnectionState()
{
	return getConnectionStatus().state;
}

CIRCDDB::ConnectionStatus CIRCDDBMultiClient::getConnectionStatus()
{
	std::size_t connected = 0U;
	int progress = 0;
	bool error = false;
	for (auto* client : m_clients) {
		const int state = client->getConnectionState();
		if (state == 7)
			++connected;
		else if (state == 10)
			error = true;
		else if (state > progress)
			progress = state;
	}

	// Derive the overall state and the log count from the same readings.
	if (connected != 0U)
		return {7, connected, m_clients.size()};
	if (progress != 0)
		return {progress, 0U, m_clients.size()};

	return {error ? 10 : 0, 0U, m_clients.size()};
}

bool CIRCDDBMultiClient::sendHeard(const std::string & myCall, const std::string & myCallExt, const std::string & yourCall, const std::string & rpt1, const std::string & rpt2, unsigned char flag1, unsigned char flag2, unsigned char flag3)
{
	bool result = true;

	for (unsigned int i = 0; i < m_clients.size(); i++) {
		result = m_clients[i]->sendHeard(myCall, myCallExt, yourCall, rpt1, rpt2, flag1, flag2, flag3) && result;
	}

	return result;
}

bool CIRCDDBMultiClient::sendHeardWithTXMsg(const std::string & myCall, const std::string & myCallExt, const std::string & yourCall, const std::string & rpt1, const std::string & rpt2, unsigned char flag1, unsigned char flag2, unsigned char flag3, const std::string & network_destination, const std::string & tx_message)
{
	bool result = true;

	for (unsigned int i = 0; i < m_clients.size(); i++) {
		result = m_clients[i]->sendHeardWithTXMsg(myCall, myCallExt, yourCall, rpt1, rpt2, flag1, flag2, flag3, network_destination, tx_message) && result;
	}

	return result;
}

bool CIRCDDBMultiClient::sendHeardWithTXStats(const std::string & myCall, const std::string & myCallExt, const std::string & yourCall, const std::string & rpt1, const std::string & rpt2, unsigned char flag1, unsigned char flag2, unsigned char flag3, int num_dv_frames, int num_dv_silent_frames, int num_bit_errors)
{
	bool result = true;

	for (unsigned int i = 0; i < m_clients.size(); i++) {
		result = m_clients[i]->sendHeardWithTXStats(myCall, myCallExt, yourCall, rpt1, rpt2, flag1, flag2, flag3, num_dv_frames, num_dv_silent_frames, num_bit_errors) && result;
	}

	return result;
}

void CIRCDDBMultiClient::sendDStarGatewayInfo(const std::string subcommand, const std::vector<std::string> parms)
{
	for (unsigned int i = 0; i < m_clients.size(); i++) {
		m_clients[i]->sendDStarGatewayInfo(subcommand, parms);
	}
}

bool CIRCDDBMultiClient::findGateway(const std::string & gatewayCallsign)
{
	startQuery(gatewayCallsign, CIRCDDBMultiClientQuery("", "", gatewayCallsign, {}, "", "", IDRT_GATEWAY));
	bool result = true;
	for (unsigned int i = 0; i < m_clients.size(); i++) {
		result = m_clients[i]->findGateway(gatewayCallsign) && result;
	}

	return result;
}

bool CIRCDDBMultiClient::findRepeater(const std::string & repeaterCallsign)
{
	startQuery(repeaterCallsign, CIRCDDBMultiClientQuery("", repeaterCallsign, "", {}, "", "", IDRT_REPEATER));
	bool result = true;
	for (unsigned int i = 0; i < m_clients.size(); i++) {
		result = m_clients[i]->findRepeater(repeaterCallsign) && result;
	}

	return result;
}

bool CIRCDDBMultiClient::findUser(const std::string & userCallsign)
{
	startQuery(userCallsign, CIRCDDBMultiClientQuery(userCallsign, "", "", {}, "", "", IDRT_USER));
	bool result = true;
	for (unsigned int i = 0; i < m_clients.size(); i++) {
		result = m_clients[i]->findUser(userCallsign) && result;
	}

	return result;
}

bool CIRCDDBMultiClient::notifyRepeaterG2NatTraversal(const std::string& repeater)
{
	// NAT traversal message does not expect a response over IRC
	bool result = true;
	for (unsigned int i = 0; i < m_clients.size(); i++) {
		result = m_clients[i]->notifyRepeaterG2NatTraversal(repeater) && result;
	}

	return result;
}

bool CIRCDDBMultiClient::notifyRepeaterDextraNatTraversal(const std::string& repeater, unsigned int myPort)
{
	// NAT traversal message does not expect a response over IRC
	bool result = true;
	for (unsigned int i = 0; i < m_clients.size(); i++) {
		result = m_clients[i]->notifyRepeaterDextraNatTraversal(repeater, myPort) && result;
	}

	return result;
}

bool CIRCDDBMultiClient::notifyRepeaterDPlusNatTraversal(const std::string& repeater, unsigned int myPort)
{
	// NAT traversal message does not expect a response over IRC
	bool result = true;
	for (unsigned int i = 0; i < m_clients.size(); i++) {
		result = m_clients[i]->notifyRepeaterDPlusNatTraversal(repeater, myPort) && result;
	}

	return result;
}

bool CIRCDDBMultiClient::receiveNATTraversalG2(std::string& address)
{
	auto item = checkAndGetNextResponse(IDRT_NATTRAVERSAL_G2, "CIRCDDBMultiClient::receiveNATTraversalG2: unexpected response type");
	if (!item)
		return false;

	address = item->getNATAddress();
	return true;
}

bool CIRCDDBMultiClient::receiveNATTraversalDextra(std::string& address, std::string& remotePort)
{
	auto item = checkAndGetNextResponse(IDRT_NATTRAVERSAL_DEXTRA, "CIRCDDBMultiClient::receiveNATTraversalDextra: unexpected response type");
	if (!item)
		return false;

	address = item->getNATAddress();
	remotePort = item->getRemotePort();
	return true;
}

bool CIRCDDBMultiClient::receiveNATTraversalDPlus(std::string& address, std::string& remotePort)
{
	auto item = checkAndGetNextResponse(IDRT_NATTRAVERSAL_DPLUS, "CIRCDDBMultiClient::receiveNATTraversalDPlus: unexpected response type");
	if (!item)
		return false;

	address = item->getNATAddress();
	remotePort = item->getRemotePort();
	return true;
}

IRCDDB_RESPONSE_TYPE CIRCDDBMultiClient::getMessageType()
{
	// Check deadlines even when all connections are silent.
	expireQueries();
	for (unsigned int i = 0; i < m_clients.size(); i++) {
		std::string user = "", repeater = "", gateway = "", address = "", timestamp = "", key = "", port ="";

		CIPAddresses addresses;
		IRCDDB_RESPONSE_TYPE type = m_clients[i]->getMessageType();

		switch (type) {
			case IDRT_USER: {
				if (!m_clients[i]->receiveUser(user, repeater, gateway, addresses, timestamp))
					type = IDRT_NONE;
				key = user;
				break;
			}
			case IDRT_GATEWAY: {
				if (!m_clients[i]->receiveGateway(gateway, addresses))
					type = IDRT_NONE;
				key = gateway;
				break;
			}
			case IDRT_REPEATER: {
				if (!m_clients[i]->receiveRepeater(repeater, gateway, addresses))
					type = IDRT_NONE;
				key = repeater;
				break;
			}
			case IDRT_NATTRAVERSAL_G2: {
				if (!m_clients[i]->receiveNATTraversalG2(address))
					type = IDRT_NONE;
				break;
			}
			case IDRT_NATTRAVERSAL_DEXTRA: {
				if (!m_clients[i]->receiveNATTraversalDextra(address, port))
					type = IDRT_NONE;
				break;
			}
			case IDRT_NATTRAVERSAL_DPLUS: {
				if (!m_clients[i]->receiveNATTraversalDPlus(address, port))
					type = IDRT_NONE;
				break;
			}
			case IDRT_NONE: {
			default:
				break;
			}
		}

		if (type == IDRT_NONE)
			continue;

		std::lock_guard<std::mutex> lock(m_queriesLock);
		auto it = m_pending.find({type, key});
		if (it == m_pending.end()) {
			// Unsolicited directory updates and NAT notifications bypass aggregation.
			m_responseQueue.emplace_back(user, repeater, gateway, addresses, timestamp, port, type, address);
			continue;
		}

		auto& pending = it->second;
		// A repeated report may be newer but cannot stand in for another network.
		pending.result.Update(user, repeater, gateway, addresses, timestamp, port);
		pending.responders.insert(i);
		if (pending.responders.size() == m_clients.size()) {
			m_responseQueue.push_back(std::move(pending.result));
			m_pending.erase(it);
		}
	}

	std::lock_guard<std::mutex> lock(m_queriesLock);
	return m_responseQueue.empty() ? IDRT_NONE : m_responseQueue.front().getType();
}

bool CIRCDDBMultiClient::receiveRepeater(std::string & repeaterCallsign, std::string & gatewayCallsign, CIPAddresses& addresses)
{
	auto item = checkAndGetNextResponse(IDRT_REPEATER, "CIRCDDBMultiClient::receiveRepeater: unexpected response type");
	if (!item)
		return false;

	repeaterCallsign = item->getRepeater();
	gatewayCallsign = item->getGateway();
	addresses = item->getAddresses();
	return true;
}

bool CIRCDDBMultiClient::receiveGateway(std::string & gatewayCallsign, CIPAddresses& addresses)
{
	auto item = checkAndGetNextResponse(IDRT_GATEWAY, "CIRCDDBMultiClient::receiveGateway: unexpected response type");
	if (!item)
		return false;

	gatewayCallsign = item->getGateway();
	addresses = item->getAddresses();
	return true;
}

bool CIRCDDBMultiClient::receiveUser(std::string & userCallsign, std::string & repeaterCallsign, std::string & gatewayCallsign, CIPAddresses& addresses)
{
	std::string dummy;
	return receiveUser(userCallsign, repeaterCallsign, gatewayCallsign, addresses, dummy);
}

bool CIRCDDBMultiClient::receiveUser(std::string & userCallsign, std::string & repeaterCallsign, std::string & gatewayCallsign, CIPAddresses& addresses, std::string & timeStamp)
{
	auto item = checkAndGetNextResponse(IDRT_USER, "CIRCDDBMultiClient::receiveUser: unexpected response type");
	if (!item)
		return false;

	userCallsign = item->getUser();
	repeaterCallsign = item->getRepeater();
	gatewayCallsign = item->getGateway();
	addresses = item->getAddresses();
	timeStamp = item->getTimestamp();
	return true;
}

void CIRCDDBMultiClient::close()
{
	for (unsigned int i = 0; i < m_clients.size(); i++) {
		m_clients[i]->close();
	}
}

std::optional<CIRCDDBMultiClientQuery> CIRCDDBMultiClient::checkAndGetNextResponse(IRCDDB_RESPONSE_TYPE expectedType, const std::string& errorMessage)
{
	std::lock_guard<std::mutex> lock(m_queriesLock);
	if (m_responseQueue.empty() || m_responseQueue.front().getType() != expectedType) {
		CLog::logInfo("%s", errorMessage.c_str());
		return std::nullopt;
	}

	auto result = std::move(m_responseQueue.front());
	m_responseQueue.pop_front();
	return result;
}

void CIRCDDBMultiClient::startQuery(const std::string& key, CIRCDDBMultiClientQuery query)
{
	std::lock_guard<std::mutex> lock(m_queriesLock);
	const QueryKey id{query.getType(), key};
	// A new lookup for this callsign starts with no answers and a fresh deadline.
	m_pending.insert_or_assign(id, PendingQuery{std::move(query), now() + IRCDDB_QUERY_TIMEOUT, {}});
}

void CIRCDDBMultiClient::expireQueries()
{
	std::lock_guard<std::mutex> lock(m_queriesLock);
	const auto current = now();
	for (auto it = m_pending.begin(); it != m_pending.end();) {
		if (current < it->second.deadline) {
			++it;
			continue;
		}

		// Even a silent lookup must release the waiting repeater with its original key.
		m_responseQueue.push_back(std::move(it->second.result));
		it = m_pending.erase(it);
	}
}
