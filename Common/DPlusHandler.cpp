/*
 *   Copyright (C) 2012,2013,2015 by Jonathan Naylor G4KLX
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
#include <cstring>

#include "RepeaterHandler.h"
#include "DPlusHandler.h"
#include "DStarDefines.h"
#include "Utils.h"
#include "Log.h"
#include <memory>
#include "StringUtils.h"

CCacheManager* CDPlusHandler::m_cache = nullptr;
unsigned int               CDPlusHandler::m_maxReflectors = 0U;
unsigned int               CDPlusHandler::m_maxDongles = 0U;
CDPlusHandler**            CDPlusHandler::m_reflectors = NULL;

std::string                   CDPlusHandler::m_gatewayCallsign;
std::string                   CDPlusHandler::m_dplusLogin;
CDPlusProtocolHandlerPool* CDPlusHandler::m_pool = NULL;
CDPlusProtocolHandler*     CDPlusHandler::m_incoming = NULL;

bool                       CDPlusHandler::m_stateChange = false;

CDPlusAuthenticator*       CDPlusHandler::m_authenticator = NULL;
CHeaderLogger*             CDPlusHandler::m_headerLogger = NULL;

CCallsignList*             CDPlusHandler::m_whiteList = NULL;
CCallsignList*             CDPlusHandler::m_blackList = NULL;


CDPlusHandler::CDPlusHandler(IReflectorCallback* handler, const std::string& repeater, const std::string& reflector, CDPlusProtocolHandler* protoHandler, const CIPEndpoint& peer) :
m_repeater(repeater),
m_callsign(m_dplusLogin),
m_reflector(reflector),
m_handler(protoHandler),
m_peer(peer),
m_direction(DIR_OUTGOING),
m_linkState(DPLUS_LINKING),
m_destination(handler),
m_time(),
m_pollTimer(1000U, 1U),			// 1s
m_pollInactivityTimer(1000U, 30U),
m_tryTimer(1000U, 1U),
m_tryCount(0U),
m_dPlusId(0x00U),
m_dPlusSeq(0x00U),
m_inactivityTimer(1000U, NETWORK_TIMEOUT),
m_header(NULL)
{
	assert(protoHandler != NULL);
	assert(handler != NULL);
	assert(peer.getPort() > 0U);

	m_pollInactivityTimer.start();
	m_tryTimer.start();

	m_time = ::time(NULL);

	m_callsign.resize(LONG_CALLSIGN_LENGTH, ' ');
	auto band = m_repeater[LONG_CALLSIGN_LENGTH - 1U];
	m_callsign[LONG_CALLSIGN_LENGTH - 1U] = band;
}

CDPlusHandler::CDPlusHandler(CDPlusProtocolHandler* protoHandler, const CIPEndpoint& peer) :
m_repeater(),
m_callsign(),
m_reflector(),
m_handler(protoHandler),
m_peer(peer),
m_direction(DIR_INCOMING),
m_linkState(DPLUS_LINKING),
m_destination(NULL),
m_time(),
m_pollTimer(1000U, 1U),					// 1s
m_pollInactivityTimer(1000U, 10U),		// 10s
m_tryTimer(1000U),
m_tryCount(0U),
m_dPlusId(0x00U),
m_dPlusSeq(0x00U),
m_inactivityTimer(1000U, NETWORK_TIMEOUT),
m_header(NULL)
{
	assert(protoHandler != NULL);
	assert(peer.getPort() > 0U);

	m_pollTimer.start();
	m_pollInactivityTimer.start();

	m_time = ::time(NULL);
}

CDPlusHandler::~CDPlusHandler()
{
	if (m_direction == DIR_OUTGOING)
		m_pool->release(m_handler);

	delete m_header;
}

void CDPlusHandler::initialise(unsigned int maxReflectors, CCacheManager& cache)
{
	assert(maxReflectors > 0U);

	m_cache = &cache;
	m_maxReflectors = maxReflectors;

	m_reflectors = new CDPlusHandler*[m_maxReflectors];
	for (unsigned int i = 0U; i < m_maxReflectors; i++)
		m_reflectors[i] = NULL;
}

void CDPlusHandler::startAuthenticator(const std::string& address4, const std::string& address6, bool preferIPv6, CCacheManager* cache)
{
	assert(cache != NULL);

	m_authenticator = new CDPlusAuthenticator(m_dplusLogin, m_gatewayCallsign, address4, address6, preferIPv6, cache);
	m_authenticator->start();
}

void CDPlusHandler::setCallsign(const std::string& callsign)
{
	m_gatewayCallsign = callsign;
}

void CDPlusHandler::setDPlusProtocolHandlerPool(CDPlusProtocolHandlerPool* pool)
{
	assert(pool != NULL);

	m_pool = pool;
}

void CDPlusHandler::setDPlusProtocolIncoming(CDPlusProtocolHandler* handler)
{
	assert(handler != NULL);

	m_incoming = handler;
}

void CDPlusHandler::setDPlusLogin(const std::string& dplusLogin)
{
	m_dplusLogin = dplusLogin;
}

void CDPlusHandler::setHeaderLogger(CHeaderLogger* logger)
{
	m_headerLogger = logger;
}

void CDPlusHandler::setMaxDongles(unsigned int maxDongles)
{
	m_maxDongles = maxDongles;
}

void CDPlusHandler::setWhiteList(CCallsignList* list)
{
	assert(list != NULL);

	m_whiteList = list;
}

void CDPlusHandler::setBlackList(CCallsignList* list)
{
	assert(list != NULL);

	m_blackList = list;
}

void CDPlusHandler::getInfo(IReflectorCallback* handler, CRemoteRepeaterData& data)
{
	assert(handler != NULL);

	for (unsigned int i = 0U; i < m_maxReflectors; i++) {
		CDPlusHandler* reflector = m_reflectors[i];
		if (reflector != NULL) {
			if (reflector->m_destination == handler && reflector->m_linkState != DPLUS_UNLINKING)
				data.addLink(reflector->m_reflector, PROTO_DPLUS, reflector->m_linkState == DPLUS_LINKED, reflector->m_direction, true);
		}
	}
}

std::string CDPlusHandler::getDongles()
{
	std::string dongles;

	for (unsigned int i = 0U; i < m_maxReflectors; i++) {
		CDPlusHandler* reflector = m_reflectors[i];

		if (reflector != NULL && reflector->m_direction == DIR_INCOMING) {
			dongles += "P:";
			dongles += reflector->m_reflector;
			dongles += "  ";
		}
	}

	return dongles;
}

bool CDPlusHandler::matches(const CIPEndpoint& peer, unsigned int localPort) const
{
	return m_peer == peer && m_handler->getPort() == localPort;
}

void CDPlusHandler::process(CHeaderData& header)
{
	for (unsigned int i = 0U; i < m_maxReflectors; i++) {
		CDPlusHandler* reflector = m_reflectors[i];
		if (reflector != NULL && reflector->matches(header.getDestination(), header.getMyPort())) {
			reflector->processInt(header);
			return;
		}
	}
}

void CDPlusHandler::process(CAMBEData& data)
{
	for (unsigned int i = 0U; i < m_maxReflectors; i++) {
		CDPlusHandler* reflector = m_reflectors[i];
		if (reflector != NULL && reflector->matches(data.getDestination(), data.getMyPort())) {
			reflector->processInt(data);
			return;
		}
	}
}

void CDPlusHandler::process(const CPollData& poll)
{
	for (unsigned int i = 0U; i < m_maxReflectors; i++) {
		CDPlusHandler* reflector = m_reflectors[i];
		if (reflector != NULL && reflector->matches(poll.getDestination(), poll.getMyPort())) {
			reflector->m_pollInactivityTimer.start();
			return;
		}
	}
	CLog::logInfo("Incoming poll from unknown D-Plus dongle");
}

void CDPlusHandler::process(CConnectData& connect)
{
	const CD_TYPE type = connect.getType();
	const auto& peer = connect.getDestination();
	for (unsigned int i = 0U; i < m_maxReflectors; i++) {
		CDPlusHandler* reflector = m_reflectors[i];
		if (reflector != NULL && reflector->matches(peer, connect.getMyPort())) {
			if (reflector->processInt(connect, type)) {
				delete reflector;
				m_reflectors[i] = NULL;
			}
			return;
		}
	}

	// Only the listening socket may accept a new dongle.
	if (type != CT_LINK1 || m_incoming == NULL || connect.getMyPort() != m_incoming->getPort())
		return;

	// Check to see if we are allowed to accept it
	unsigned int count = 0U;
	for (unsigned int i = 0U; i < m_maxReflectors; i++) {
		if (m_reflectors[i] != NULL &&
			m_reflectors[i]->m_direction == DIR_INCOMING)
			count++;
	}

	if (count >= m_maxDongles)
		return;

	CDPlusHandler* dplus = new CDPlusHandler(m_incoming, peer);

	bool found = false;

	for (unsigned int i = 0U; i < m_maxReflectors; i++) {
		if (m_reflectors[i] == NULL) {
			m_reflectors[i] = dplus;
			found = true;
			break;
		}
	}

	if (found) {
		CConnectData reply(CT_LINK1, peer);
		m_incoming->writeConnect(reply);
	} else {
		CLog::logError("No space to add new D-Plus dongle, ignoring");
		delete dplus;
	}
}

void CDPlusHandler::link(IReflectorCallback* handler, const std::string& repeater, const std::string &gateway, const CIPEndpoint& peer, unsigned int& localPort)
{
	localPort = 0U;
	if (m_pool == NULL || !peer.getAddress().isValid() || peer.getPort() == 0U)
		return;
	CDPlusProtocolHandler* protoHandler = m_pool->getHandler();
	if (protoHandler == NULL)
		return;
	if (!protoHandler->supports(peer.getAddress())) {
		m_pool->release(protoHandler);
		return;
	}

	CDPlusHandler* dplus = new CDPlusHandler(handler, repeater, gateway, protoHandler, peer);

	bool found = false;

	for (unsigned int i = 0U; i < m_maxReflectors; i++) {
		if (m_reflectors[i] == NULL) {
			m_reflectors[i] = dplus;
			found = true;
			break;
		}
	}

	if (found) {
		CConnectData connect(CT_LINK1, peer);
		localPort = protoHandler->getPort();
		protoHandler->writeConnect(connect);
		m_stateChange = true;
	} else {
		CLog::logError(("No space to add new D-Plus reflector, ignoring"));
		delete dplus;
	}
}

void CDPlusHandler::relink(IReflectorCallback* handler, const std::string &gateway)
{
	for (unsigned int i = 0U; i < m_maxReflectors; i++) {
		if (m_reflectors[i] != NULL && m_reflectors[i]->m_direction == DIR_OUTGOING) {
			if (m_reflectors[i]->m_destination == handler) {
				m_reflectors[i]->m_reflector = gateway;
				m_reflectors[i]->m_dPlusId   = 0x00U;
				m_reflectors[i]->m_dPlusSeq  = 0x00U;
				m_stateChange = true;
				return;
			}
		}
	}	
}

void CDPlusHandler::unlink(IReflectorCallback* handler, const std::string& callsign, bool exclude)
{
	for (unsigned int i = 0U; i < m_maxReflectors; i++) {
		CDPlusHandler* reflector = m_reflectors[i];

		if (reflector != NULL) {
			bool found = false;

			if (exclude) {
				if (reflector->m_direction == DIR_OUTGOING && reflector->m_destination == handler && reflector->m_reflector != callsign) {
					CLog::logInfo("Removing outgoing D-Plus link %s, %s", reflector->m_repeater.c_str(), reflector->m_reflector.c_str());

					if (reflector->m_linkState == DPLUS_LINKING || reflector->m_linkState == DPLUS_LINKED) {
						CConnectData connect(CT_UNLINK, reflector->m_peer);
						reflector->m_handler->writeConnect(connect);
						reflector->m_handler->writeConnect(connect);

						reflector->m_linkState = DPLUS_UNLINKING;
						reflector->m_tryTimer.start(1U);
						reflector->m_pollTimer.stop();
						reflector->m_pollInactivityTimer.stop();
						reflector->m_tryCount = 0U;
					}

					found = true;
				}
			} else {
				if (reflector->m_destination == handler && reflector->m_reflector == callsign) {
					CLog::logInfo(("Removing D-Plus link %s, %s"), reflector->m_repeater.c_str(), reflector->m_reflector.c_str());

					if (reflector->m_linkState == DPLUS_LINKING || reflector->m_linkState == DPLUS_LINKED) {
						CConnectData connect(CT_UNLINK, reflector->m_peer);
						reflector->m_handler->writeConnect(connect);
						reflector->m_handler->writeConnect(connect);

						reflector->m_linkState = DPLUS_UNLINKING;
						reflector->m_tryTimer.start(1U);
						reflector->m_pollTimer.stop();
						reflector->m_pollInactivityTimer.stop();
						reflector->m_tryCount = 0U;
					}

					found = true;
				}
			}

			// If an active link with incoming traffic, send an EOT to the repeater
			if (found) {
				if (reflector->m_dPlusId != 0x00U) {
					unsigned int seq = reflector->m_dPlusSeq + 1U;
					if (seq == 21U)
						seq = 0U;

					CAMBEData data;
					data.setData(END_PATTERN_BYTES, DV_FRAME_LENGTH_BYTES);
					data.setSeq(seq);
					data.setEnd(true);
					data.setId(reflector->m_dPlusId);

					reflector->m_destination->process(data, reflector->m_direction, AS_DPLUS);
				}

				// Explicit outgoing unlink completes locally.
				// The handler is removed before an ACK can arrive.
				const bool notify = !exclude &&
				    reflector->m_direction == DIR_OUTGOING &&
				    reflector->m_linkState == DPLUS_UNLINKING;
				const std::string removedCallsign =
				    notify ? reflector->m_reflector : std::string();

				m_stateChange = true;
				delete m_reflectors[i];
				m_reflectors[i] = NULL;

				if (notify)
				    handler->linkFailed(DP_DPLUS, removedCallsign, false);
			}
		}
	}
}

void CDPlusHandler::unlink()
{
	for (unsigned int i = 0U; i < m_maxReflectors; i++) {
		CDPlusHandler* reflector = m_reflectors[i];
		if (reflector != NULL) {
			if (!reflector->m_reflector.empty())
				CLog::logInfo(("Unlinking from D-Plus reflector or dongle %s"), reflector->m_reflector.c_str());

			CConnectData connect(CT_UNLINK, reflector->m_peer);
			reflector->m_handler->writeConnect(connect);
			reflector->m_handler->writeConnect(connect);
			reflector->m_tryTimer.start(1U);
			reflector->m_pollTimer.stop();
			reflector->m_pollInactivityTimer.stop();
			reflector->m_tryCount = 0U;
		}
	}	
}

void CDPlusHandler::writeHeader(IReflectorCallback* handler, CHeaderData& header, DIRECTION direction)
{
	for (unsigned int i = 0U; i < m_maxReflectors; i++) {
		if (m_reflectors[i] != NULL)
			m_reflectors[i]->writeHeaderInt(handler, header, direction);
	}	
}

void CDPlusHandler::writeAMBE(IReflectorCallback* handler, CAMBEData& data, DIRECTION direction)
{
	for (unsigned int i = 0U; i < m_maxReflectors; i++) {
		if (m_reflectors[i] != NULL)
			m_reflectors[i]->writeAMBEInt(handler, data, direction);
	}	
}

void CDPlusHandler::gatewayUpdate(const std::string& gateway)
{
	std::unique_ptr<CGatewayData> data;
	for (unsigned int i = 0U; i < m_maxReflectors; i++) {
		auto* reflector = m_reflectors[i];
		if (reflector == nullptr || reflector->m_reflector.empty())
			continue;
		if (reflector->m_reflector.compare(0, LONG_CALLSIGN_LENGTH - 1U, gateway, 0, LONG_CALLSIGN_LENGTH - 1U) != 0)
			continue;

		// Read one snapshot only if a link uses this gateway.
		if (data == nullptr) {
			data.reset(m_cache->findGateway(gateway));
			if (data == nullptr)
				return;
		}

		// An established link keeps its address family and remote port.
		const auto& peer = reflector->m_peer;
		const auto& current = peer.getAddress();
		const auto& updated = current.isIPv6() ? data->getAddress6() : data->getAddress4();
		if (!updated.isValid() || updated == current || !reflector->m_handler->supports(updated))
			continue;

		CLog::logInfo("Changing IP address of D-Plus gateway or reflector %s to %s", reflector->m_reflector.c_str(), updated.toString().c_str());
		reflector->m_peer = CIPEndpoint(updated, peer.getPort());
	}
}

void CDPlusHandler::clock(unsigned int ms)
{
	for (unsigned int i = 0U; i < m_maxReflectors; i++) {
		if (m_reflectors[i] != NULL) {
			bool ret = m_reflectors[i]->clockInt(ms);
			if (ret) {
				delete m_reflectors[i];
				m_reflectors[i] = NULL;
			}
		}
	}
}

void CDPlusHandler::finalise()
{
	if (m_authenticator != nullptr) {
		m_authenticator->stop();
		delete m_authenticator;
		m_authenticator = nullptr;
	}

	for (unsigned int i = 0U; i < m_maxReflectors; i++)
		delete m_reflectors[i];

	delete[] m_reflectors;
	m_reflectors = NULL;
	m_maxReflectors = 0U;
	m_cache = nullptr;
	m_incoming = NULL;
	m_pool = NULL;
}

void CDPlusHandler::processInt(CHeaderData& header)
{
	std::string     my = header.getMyCall1();
	std::string   rpt1 = header.getRptCall1();
	std::string   rpt2 = header.getRptCall2();
	unsigned int id = header.getId();

	if (m_whiteList != NULL) {
		bool res = m_whiteList->isInList(my);
		if (!res) {
			CLog::logInfo(("%s rejected from D-Plus as not found in the white list"), my.c_str());
			m_dPlusId = 0x00U;
			return;
		}
	}

	if (m_blackList != NULL) {
		bool res = m_blackList->isInList(my);
		if (res) {
			CLog::logInfo(("%s rejected from D-Plus as found in the black list"), my.c_str());
			m_dPlusId = 0x00U;
			return;
		}
	}

	if (m_linkState != DPLUS_LINKED)
		return;

	switch (m_direction) {
		case DIR_OUTGOING:
			if (m_reflector == rpt1 || m_reflector == rpt2) {
				// If we're already processing, ignore the new header
				if (m_dPlusId != 0x00U)
					return;

				// Write to Header.log if it's enabled
				if (m_headerLogger != NULL)
					m_headerLogger->write("DPlus", header);

				m_dPlusId  = id;
				m_dPlusSeq = 0x00U;
				m_inactivityTimer.start();
				m_pollInactivityTimer.start();

				delete m_header;

				m_header = new CHeaderData(header);
				m_header->setCQCQCQ();
				m_header->setFlags(0x00U, 0x00U, 0x00U);

				m_destination->process(*m_header, m_direction, AS_DPLUS);
			}
			break;

		case DIR_INCOMING: {
				m_destination = CRepeaterHandler::findDVRepeater(rpt1);
				if (m_destination == NULL) {
					m_destination = CRepeaterHandler::findDVRepeater(rpt2);
					if (m_destination == NULL)
						return;
				}

				if (m_dPlusId != 0x00U)
					return;

				// Write to Header.log if it's enabled
				if (m_headerLogger != NULL)
					m_headerLogger->write(("DPlus"), header);

				m_dPlusId  = id;
				m_dPlusSeq = 0x00U;
				m_inactivityTimer.start();
				m_pollInactivityTimer.start();

				delete m_header;

				m_header = new CHeaderData(header);
				m_header->setCQCQCQ();
				m_header->setFlags(0x00U, 0x00U, 0x00U);

				m_destination->process(*m_header, m_direction, AS_DPLUS);
			}
			break;
	}
}

void CDPlusHandler::processInt(CAMBEData& data)
{
	unsigned int id = data.getId();

	if (m_linkState != DPLUS_LINKED || m_dPlusId == 0U || m_dPlusId != id || m_destination == NULL)
		return;

	m_dPlusSeq = data.getSeq();

	// Send the header every 21 frames, if we have it
	if (m_dPlusSeq == 0U && m_header != NULL)
		m_destination->process(*m_header, m_direction, AS_DUP);

	m_inactivityTimer.start();
	m_pollInactivityTimer.start();

	m_destination->process(data, m_direction, AS_DPLUS);

	if (data.isEnd()) {
		m_dPlusId  = 0x00U;
		m_dPlusSeq = 0x00U;

		delete m_header;
		m_header = NULL;

		m_inactivityTimer.stop();
	}
}

bool CDPlusHandler::processInt(CConnectData& connect, CD_TYPE type)
{
	switch (m_direction) {
		case DIR_OUTGOING:
			switch (type) {
				case CT_ACK:
					if (m_linkState == DPLUS_LINKING) {
						CLog::logInfo(("D-Plus ACK message received from %s"), m_reflector.c_str());
						m_destination->linkUp(DP_DPLUS, m_reflector);
						m_stateChange = true;
						m_linkState   = DPLUS_LINKED;
						m_tryTimer.stop();
						m_pollTimer.start();
						m_pollInactivityTimer.start();
					}
					return false;

				case CT_NAK:
					if (m_linkState == DPLUS_LINKING) {
						CLog::logInfo(("D-Plus NAK message received from %s"), m_reflector.c_str());
						m_destination->linkRefused(DP_DPLUS, m_reflector);
						CConnectData reply(CT_UNLINK, connect.getDestination());
						m_handler->writeConnect(reply);
						m_tryTimer.stop();
					}
					return true;

				case CT_UNLINK:
					if (m_linkState == DPLUS_UNLINKING) {
						CLog::logInfo(("D-Plus disconnect acknowledgement received from %s"), m_reflector.c_str());
						m_destination->linkFailed(DP_DPLUS, m_reflector, false);
						m_stateChange = true;
						m_tryTimer.stop();
					}
					return true;

				case CT_LINK1: {
						CConnectData reply(m_dplusLogin, CT_LINK2, connect.getDestination());
						m_handler->writeConnect(reply);
						m_tryTimer.stop();
					}
					return false;

				default:
					return false;
			}
			break;

		case DIR_INCOMING:
			switch (type) {
				case CT_LINK2: {
						m_reflector = connect.getRepeater();
						CLog::logInfo(("D-Plus dongle link to %s has started"), m_reflector.c_str());
						CConnectData reply(CT_ACK, m_peer);
						m_handler->writeConnect(reply);
						m_linkState   = DPLUS_LINKED;
						m_stateChange = true;
					}
					return false;

				case CT_UNLINK:
					if (m_linkState == DPLUS_LINKED) {
						CLog::logInfo(("D-Plus dongle link to %s has ended (unlinked)"), m_reflector.c_str());
						m_stateChange = true;
						m_handler->writeConnect(connect);
					}
					return true;

				default:
					return false;
			}
			break;
	}

	return false;
}

void CDPlusHandler::retryLink()
{
	if (m_direction != DIR_OUTGOING)
		return;

	const auto address = m_destination->getReconnectAddress(DP_DPLUS, m_peer.getAddress());
	if (!address.isValid() || !m_handler->supports(address))
		return;

	m_peer = CIPEndpoint(address, m_peer.getPort());
	CConnectData request(CT_LINK1, m_peer);
	m_handler->writeConnect(request);
}

bool CDPlusHandler::clockInt(unsigned int ms)
{
	m_tryTimer.clock(ms);
	m_pollTimer.clock(ms);
	m_inactivityTimer.clock(ms);
	m_pollInactivityTimer.clock(ms);

	if (m_pollInactivityTimer.isRunning() && m_pollInactivityTimer.hasExpired()) {
		m_pollInactivityTimer.start();

		delete m_header;
		m_header = NULL;

		m_stateChange = true;
		m_dPlusId     = 0x00U;
		m_dPlusSeq    = 0x00U;

		if (!m_reflector.empty()) {
			switch (m_linkState) {
				case DPLUS_LINKING:
					CLog::logInfo(("D-Plus link to %s has failed to connect"), m_reflector.c_str());
					break;
				case DPLUS_LINKED:
					CLog::logInfo(("D-Plus link to %s has failed (poll inactivity)"), m_reflector.c_str());
					break;
				case DPLUS_UNLINKING:
					CLog::logInfo(("D-Plus link to %s has failed to disconnect cleanly"), m_reflector.c_str());
					break;
				default:
					break;
			}
		}

		if (m_direction == DIR_OUTGOING) {
			bool reconnect = m_destination->linkFailed(DP_DPLUS, m_reflector, true);
			if (reconnect) {
				m_pollTimer.stop();
				retryLink();
				m_linkState = DPLUS_LINKING;
				m_tryTimer.start(1U);
				m_tryCount = 0U;
				return false;
			}
		}

		return true;
	}

	if (m_pollTimer.isRunning() && m_pollTimer.hasExpired()) {
		CPollData poll(m_peer);
		m_handler->writePoll(poll);

		m_pollTimer.start();
	}

	if (m_tryTimer.isRunning() && m_tryTimer.hasExpired()) {
		switch (m_linkState) {
			case DPLUS_LINKING:
				retryLink();
				break;

			case DPLUS_UNLINKING: {
					CConnectData connect(CT_UNLINK, m_peer);
					m_handler->writeConnect(connect);
					m_handler->writeConnect(connect);
				}
				break;

			default:
				break;
		}

		unsigned int timeout = calcBackoff();
		m_tryTimer.start(timeout);
	}

	if (m_inactivityTimer.isRunning() && m_inactivityTimer.hasExpired()) {
		delete m_header;
		m_header = NULL;

		m_dPlusId  = 0x00U;
		m_dPlusSeq = 0x00U;

		m_inactivityTimer.stop();
	}

	return false;
}

void CDPlusHandler::writeHeaderInt(IReflectorCallback* handler, CHeaderData& header, DIRECTION direction)
{
	assert(handler != NULL);

	if (m_linkState != DPLUS_LINKED)
		return;

	if (direction != m_direction)
		return;

	// Already is use?
	if (m_dPlusId != 0x00U)
		return;

	switch (m_direction) {
		case DIR_OUTGOING:
			if (m_destination == handler) {
				header.setRepeaters(m_callsign, m_reflector);
				header.setDestination(m_peer);
				m_handler->writeHeader(header);
			}
			break;

		case DIR_INCOMING:
			header.setDestination(m_peer);
			m_handler->writeHeader(header);
			break;
	}
}

void CDPlusHandler::writeAMBEInt(IReflectorCallback* handler, CAMBEData& data, DIRECTION direction)
{
	if (m_linkState != DPLUS_LINKED)
		return;

	if (direction != m_direction)
		return;

	// Already in use?
	if (m_dPlusId != 0x00U)
		return;

	switch (m_direction) {
		case DIR_OUTGOING:
			if (m_destination == handler) {
				data.setDestination(m_peer);
				m_handler->writeAMBE(data);
			}
			break;

		case DIR_INCOMING:
			data.setDestination(m_peer);
			m_handler->writeAMBE(data);
			break;
	}
}

bool CDPlusHandler::stateChange()
{
	bool stateChange = m_stateChange;

	m_stateChange = false;

	return stateChange;
}

void CDPlusHandler::writeStatus(std::ofstream& file)
{
	for (unsigned int i = 0U; i < m_maxReflectors; i++) {
		CDPlusHandler* reflector = m_reflectors[i];
		if (reflector != NULL) {
			std::string text;

			struct tm* tm = ::gmtime(&reflector->m_time);

			if (reflector->m_linkState == DPLUS_LINKED) {
				switch (reflector->m_direction) {
					case DIR_OUTGOING:
						text = CStringUtils::string_format("%04d-%02d-%02d %02d:%02d:%02d: DPlus link - Type: Dongle Rptr: %s Refl: %s Dir: Outgoing\n",
							tm->tm_year + 1900, tm->tm_mon + 1, tm->tm_mday, tm->tm_hour, tm->tm_min, tm->tm_sec, 
							reflector->m_repeater.c_str(), reflector->m_reflector.c_str());
						break;

					case DIR_INCOMING:
						text = CStringUtils::string_format("%04d-%02d-%02d %02d:%02d:%02d: DPlus link - Type: Dongle User: %s Dir: Incoming\n",
							tm->tm_year + 1900, tm->tm_mon + 1, tm->tm_mday, tm->tm_hour, tm->tm_min, tm->tm_sec, 
							reflector->m_reflector.c_str());
						break;
				}

				file << text;
			}
		}
	}
}

unsigned int CDPlusHandler::calcBackoff()
{
	if (m_tryCount >= 7U) {
		m_tryCount++;
		return 60U;
	}

	unsigned int timeout = 1U;

	for (unsigned int i = 0U; i < m_tryCount; i++)
		timeout *= 2U;

	m_tryCount++;

	if (timeout > 60U)
		return 60U;
	else
		return timeout;
}
