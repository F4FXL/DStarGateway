/*
 *   Copyright (c) 2021-2026 by Geoffrey Merck F4FXL / KC3FRA
 *   Copyright (C) 2010-2015 by Jonathan Naylor G4KLX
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

#include "RepeaterHandler.h"
#include "DExtraHandler.h"
#include "CacheManager.h"
#include "DStarDefines.h"
#include "Utils.h"
#include "Log.h"
#include <memory>
#include "StringUtils.h"

CCacheManager* CDExtraHandler::m_cache = nullptr;
unsigned int                CDExtraHandler::m_maxReflectors = 0U;
unsigned int                CDExtraHandler::m_maxDongles = 0U;
CDExtraHandler**            CDExtraHandler::m_reflectors = NULL;

std::string                    CDExtraHandler::m_callsign;
CDExtraProtocolHandlerPool* CDExtraHandler::m_pool = NULL;
CDExtraProtocolHandler*     CDExtraHandler::m_incoming = NULL;

bool                        CDExtraHandler::m_stateChange = false;

CHeaderLogger*              CDExtraHandler::m_headerLogger = NULL;

CCallsignList*              CDExtraHandler::m_whiteList = NULL;
CCallsignList*              CDExtraHandler::m_blackList = NULL;


CDExtraHandler::CDExtraHandler(IReflectorCallback* handler, const std::string& reflector, const std::string& repeater, CDExtraProtocolHandler* protoHandler, const CIPEndpoint& peer, DIRECTION direction) :
m_reflector(reflector),
m_repeater(repeater),
m_handler(protoHandler),
m_peer(peer),
m_direction(direction),
m_linkState(DEXTRA_LINKING),
m_destination(handler),
m_time(),
m_pollTimer(1000U, 10U),
m_pollInactivityTimer(1000U, 60U),
m_tryTimer(1000U, 1U),
m_tryCount(0U),
m_dExtraId(0x00U),
m_dExtraSeq(0x00U),
m_inactivityTimer(1000U, NETWORK_TIMEOUT),
m_header(NULL)
{
	assert(protoHandler != NULL);
	assert(handler != NULL);
	assert(peer.getPort() > 0U);

	m_pollInactivityTimer.start();

	m_time = ::time(NULL);

	if (direction == DIR_INCOMING) {
		m_pollTimer.start();
		m_stateChange = true;
		m_linkState = DEXTRA_LINKED;
	} else {
		m_linkState = DEXTRA_LINKING;
		m_tryTimer.start();
	}
}

CDExtraHandler::CDExtraHandler(CDExtraProtocolHandler* protoHandler, const std::string& reflector, const CIPEndpoint& peer, DIRECTION direction) :
m_reflector(reflector),
m_repeater(),
m_handler(protoHandler),
m_peer(peer),
m_direction(direction),
m_linkState(DEXTRA_LINKING),
m_destination(NULL),
m_time(),
m_pollTimer(1000U, 10U),
m_pollInactivityTimer(1000U, 60U),
m_tryTimer(1000U, 1U),
m_tryCount(0U),
m_dExtraId(0x00U),
m_dExtraSeq(0x00U),
m_inactivityTimer(1000U, NETWORK_TIMEOUT),
m_header(NULL)
{
	assert(protoHandler != NULL);
	assert(peer.getPort() > 0U);

	m_pollInactivityTimer.start();

	m_time = ::time(NULL);

	if (direction == DIR_INCOMING) {
		m_pollTimer.start();
		m_stateChange = true;
		m_linkState = DEXTRA_LINKED;
	} else {
		m_linkState = DEXTRA_LINKING;
		m_tryTimer.start();
	}
}

CDExtraHandler::~CDExtraHandler()
{
	if (m_direction == DIR_OUTGOING)
		m_pool->release(m_handler);

	delete m_header;
}

void CDExtraHandler::initialise(unsigned int maxReflectors, CCacheManager& cache)
{
	assert(maxReflectors > 0U);

	m_cache = &cache;
	m_maxReflectors = maxReflectors;

	m_reflectors = new CDExtraHandler*[m_maxReflectors];
	for (unsigned int i = 0U; i < m_maxReflectors; i++)
		m_reflectors[i] = NULL;
}

void CDExtraHandler::setCallsign(const std::string& callsign)
{
	m_callsign = callsign;
	m_callsign.resize(LONG_CALLSIGN_LENGTH, ' ');
	m_callsign[LONG_CALLSIGN_LENGTH - 1U] = ' ';
}

void CDExtraHandler::setDExtraProtocolIncoming(CDExtraProtocolHandler* incoming)
{
	assert(incoming != NULL);

	m_incoming = incoming;
}

void CDExtraHandler::setDExtraProtocolHandlerPool(CDExtraProtocolHandlerPool* pool)
{
	assert(pool != NULL);

	m_pool = pool;
}

void CDExtraHandler::setHeaderLogger(CHeaderLogger* logger)
{
	m_headerLogger = logger;
}

void CDExtraHandler::setMaxDongles(unsigned int maxDongles)
{
	m_maxDongles = maxDongles;
}

void CDExtraHandler::setWhiteList(CCallsignList* list)
{
	assert(list != NULL);

	m_whiteList = list;
}

void CDExtraHandler::setBlackList(CCallsignList* list)
{
	assert(list != NULL);

	m_blackList = list;
}

std::string CDExtraHandler::getIncoming(const std::string& callsign)
{
	std::string incoming;

	for (unsigned int i = 0U; i < m_maxReflectors; i++) {
		CDExtraHandler* reflector = m_reflectors[i];
		if (reflector != NULL && reflector->m_direction == DIR_INCOMING && reflector->m_repeater == callsign) {
			incoming += reflector->m_reflector;
			incoming += "  ";
		}
	}

	return incoming;
}

void CDExtraHandler::getInfo(IReflectorCallback* handler, CRemoteRepeaterData& data)
{
	assert(handler != NULL);

	for (unsigned int i = 0U; i < m_maxReflectors; i++) {
		CDExtraHandler* reflector = m_reflectors[i];
		if (reflector != NULL) {
			if (reflector->m_destination == handler) {
				if (reflector->m_direction == DIR_INCOMING && reflector->m_repeater.empty()) {
					if (reflector->m_linkState != DEXTRA_UNLINKING)
						data.addLink(reflector->m_reflector, PROTO_DEXTRA, reflector->m_linkState == DEXTRA_LINKED, DIR_INCOMING, true);
				} else {
					if (reflector->m_linkState != DEXTRA_UNLINKING)
						data.addLink(reflector->m_reflector, PROTO_DEXTRA, reflector->m_linkState == DEXTRA_LINKED, reflector->m_direction, false);
				}
			}
		}
	}
}

std::string CDExtraHandler::getDongles()
{
	std::string dongles;

	for (unsigned int i = 0U; i < m_maxReflectors; i++) {
		CDExtraHandler* reflector = m_reflectors[i];
		if (reflector != NULL && reflector->m_direction == DIR_INCOMING && reflector->m_repeater.empty()) {
			dongles += "X:";
			dongles += reflector->m_reflector;
			dongles += "  ";
		}
	}

	return dongles;
}

bool CDExtraHandler::matches(const CIPEndpoint& peer, unsigned int localPort) const
{
	return m_peer == peer && m_handler->getPort() == localPort;
}

void CDExtraHandler::process(CHeaderData& header)
{
	const auto peer = header.getDestination();
	const auto localPort = header.getMyPort();
	for (unsigned int i = 0U; i < m_maxReflectors; i++) {
		CDExtraHandler* reflector = m_reflectors[i];
		if (reflector != NULL && reflector->matches(peer, localPort))
			reflector->processInt(header);
	}
}

void CDExtraHandler::process(CAMBEData& data)
{
	const auto peer = data.getDestination();
	const auto localPort = data.getMyPort();
	for (unsigned int i = 0U; i < m_maxReflectors; i++) {
		CDExtraHandler* reflector = m_reflectors[i];
		if (reflector != NULL && reflector->matches(peer, localPort))
			reflector->processInt(data);
	}
}

void CDExtraHandler::process(const CPollData& poll)
{
	bool found = false;

	std::string    reflector = poll.getData1();
	const auto& peer = poll.getDestination();

	// Check to see if we already have a link
	for (unsigned int i = 0U; i < m_maxReflectors; i++) {
		if (m_reflectors[i] != NULL) {
			if (m_reflectors[i]->m_reflector.substr(0, LONG_CALLSIGN_LENGTH - 1U) == reflector.substr(0, LONG_CALLSIGN_LENGTH - 1U) &&
				m_reflectors[i]->matches(peer, poll.getMyPort()) &&
				m_reflectors[i]->m_linkState          == DEXTRA_LINKED) {
				m_reflectors[i]->m_pollInactivityTimer.start();
				found = true;
			}
		}
	}	

	if (found)
		return;

	// A repeater poll arriving here is an error
	if (!poll.isDongle() || m_incoming == NULL || poll.getMyPort() != m_incoming->getPort())
		return;

	// Check to see if we are allowed to accept it
	unsigned int count = 0U;
	for (unsigned int i = 0U; i < m_maxReflectors; i++) {
		if (m_reflectors[i] != NULL &&
			m_reflectors[i]->m_direction == DIR_INCOMING &&
			m_reflectors[i]->m_repeater.empty())
			count++;
	}

	if (count >= m_maxDongles)
		return;

	// An unmatched poll indicates the need for a new entry
	CLog::logInfo("New incoming DExtra Dongle from %s", reflector.c_str());

	CDExtraHandler* handler = new CDExtraHandler(m_incoming, reflector, peer, DIR_INCOMING);

	found = false;

	for (unsigned int i = 0U; i < m_maxReflectors; i++) {
		if (m_reflectors[i] == NULL) {
			m_reflectors[i] = handler;
			found = true;
			break;
		}
	}

	if (found) {
		// Return the poll
		CPollData reply(m_callsign, peer);
		m_incoming->writePoll(reply);
	} else {
		CLog::logError("No space to add new DExtra Dongle, ignoring");
		delete handler;
	}
}

void CDExtraHandler::process(CConnectData& connect)
{
	CD_TYPE type = connect.getType();

	if (type == CT_ACK || type == CT_NAK || type == CT_UNLINK) {
		for (unsigned int i = 0U; i < m_maxReflectors; i++) {
			if (m_reflectors[i] != NULL) {
				bool res = m_reflectors[i]->processInt(connect, type);
				if (res) {
					delete m_reflectors[i];
					m_reflectors[i] = NULL;
				}
			}
		}

		return;
	}

	// New links are accepted only on the incoming socket.
	if (m_incoming == NULL || connect.getMyPort() != m_incoming->getPort())
		return;
	const auto& peer = connect.getDestination();

	std::string repeaterCallsign = connect.getRepeater();

	auto band = connect.getReflector()[LONG_CALLSIGN_LENGTH - 1U];

	std::string reflectorCallsign = m_callsign;
	reflectorCallsign[LONG_CALLSIGN_LENGTH - 1U] = band;

	// Check that it isn't a duplicate
	for (unsigned int i = 0U; i < m_maxReflectors; i++) {
		if (m_reflectors[i] != NULL) {
			if (m_reflectors[i]->m_direction          == DIR_INCOMING &&
			    m_reflectors[i]->matches(peer, connect.getMyPort()) &&
			    m_reflectors[i]->m_repeater == reflectorCallsign &&
			    m_reflectors[i]->m_reflector == repeaterCallsign)
				return;
		}
	}

	// Check the validity of our repeater callsign
	IReflectorCallback* handler = CRepeaterHandler::findDVRepeater(reflectorCallsign);
	if (handler == NULL) {
		CLog::logInfo("DExtra connect to unknown reflector %s from %s", reflectorCallsign.c_str(), repeaterCallsign.c_str());
		CConnectData reply(repeaterCallsign, reflectorCallsign, CT_NAK, peer);
		m_incoming->writeConnect(reply);
		return;
	}

	// A new connect packet indicates the need for a new entry
	CLog::logInfo("New incoming DExtra link to %s from %s", reflectorCallsign.c_str(), repeaterCallsign.c_str());

	CDExtraHandler* dextra = new CDExtraHandler(handler, repeaterCallsign, reflectorCallsign, m_incoming, peer, DIR_INCOMING);

	bool found = false;
	for (unsigned int i = 0U; i < m_maxReflectors; i++) {
		if (m_reflectors[i] == NULL) {
			m_reflectors[i] = dextra;
			found = true;
			break;
		}
	}

	if (found) {
		CConnectData reply(repeaterCallsign, reflectorCallsign, CT_ACK, peer);
		m_incoming->writeConnect(reply);

		std::string callsign = repeaterCallsign;
		callsign[LONG_CALLSIGN_LENGTH - 1U] = ' ';
		CPollData poll(callsign, peer);
		m_incoming->writePoll(poll);
	} else {
		CConnectData reply(repeaterCallsign, reflectorCallsign, CT_NAK, peer);
		m_incoming->writeConnect(reply);

		CLog::logError("No space to add new DExtra repeater, ignoring");
		delete dextra;
	}
}

void CDExtraHandler::link(IReflectorCallback* handler, const std::string& repeater, const std::string &gateway, const CIPEndpoint& peer, unsigned int& localPort)
{
	localPort = 0U;
	if (m_pool == NULL || !peer.getAddress().isValid() || peer.getPort() == 0U)
		return;
	CDExtraProtocolHandler* protoHandler = m_pool->getHandler();
	if (protoHandler == NULL)
		return;
	if (!protoHandler->supports(peer.getAddress())) {
		m_pool->release(protoHandler);
		return;
	}

	CDExtraHandler* dextra = new CDExtraHandler(handler, gateway, repeater, protoHandler, peer, DIR_OUTGOING);

	bool found = false;

	for (unsigned int i = 0U; i < m_maxReflectors; i++) {
		if (m_reflectors[i] == NULL) {
			m_reflectors[i] = dextra;
			found = true;
			break;
		}
	}

	if (found) {
		localPort = protoHandler->getPort();
		CConnectData reply(repeater, gateway, CT_LINK1, peer);
		protoHandler->writeConnect(reply);
	} else {
		CLog::logError("No space to add new DExtra link, ignoring");
		delete dextra;
	}
}

void CDExtraHandler::unlink(IReflectorCallback* handler, const std::string& callsign, bool exclude)
{
	for (unsigned int i = 0U; i < m_maxReflectors; i++) {
		CDExtraHandler* reflector = m_reflectors[i];

		if (reflector != NULL) {
			bool found = false;

			if (exclude) {
				if (reflector->m_direction == DIR_OUTGOING && reflector->m_destination == handler && reflector->m_reflector != callsign) {
					CLog::logInfo("Removing outgoing DExtra link %s, %s", reflector->m_repeater.c_str(), reflector->m_reflector.c_str());

					if (reflector->m_linkState == DEXTRA_LINKING || reflector->m_linkState == DEXTRA_LINKED) {
						CConnectData connect(reflector->m_repeater, reflector->m_peer);
						reflector->m_handler->writeConnect(connect);

						reflector->m_linkState = DEXTRA_UNLINKING;

						reflector->m_destination->linkFailed(DP_DEXTRA, reflector->m_reflector, false);
					}

					found = true;
				}
			} else {
				if (reflector->m_destination == handler && reflector->m_reflector == callsign) {
					CLog::logInfo("Removing DExtra link %s, %s", reflector->m_repeater.c_str(), reflector->m_reflector.c_str());

					if (reflector->m_linkState == DEXTRA_LINKING || reflector->m_linkState == DEXTRA_LINKED) {
						CConnectData connect(reflector->m_repeater, reflector->m_peer);
						reflector->m_handler->writeConnect(connect);

						reflector->m_linkState = DEXTRA_UNLINKING;

						reflector->m_destination->linkFailed(DP_DEXTRA, reflector->m_reflector, false);
					}

					found = true;
				}
			}

			// If an active link with incoming traffic, send an EOT to the repeater
			if (found) {
				if (reflector->m_dExtraId != 0x00U) {
					unsigned int seq = reflector->m_dExtraSeq + 1U;
					if (seq == 21U)
						seq = 0U;

					CAMBEData data;
					data.setData(END_PATTERN_BYTES, DV_FRAME_LENGTH_BYTES);
					data.setSeq(seq);
					data.setEnd(true);
					data.setId(reflector->m_dExtraId);

					reflector->m_destination->process(data, reflector->m_direction, AS_DEXTRA);
				}

				m_stateChange = true;

				delete m_reflectors[i];
				m_reflectors[i] = NULL;
			}
		}
	}	
}

void CDExtraHandler::unlink()
{
	for (unsigned int i = 0U; i < m_maxReflectors; i++) {
		CDExtraHandler* reflector = m_reflectors[i];

		if (reflector != NULL) {
			if (!reflector->m_repeater.empty()) {
				CLog::logInfo("Unlinking from DExtra reflector %s", reflector->m_reflector.c_str());

				CConnectData connect(reflector->m_repeater, reflector->m_peer);
				reflector->m_handler->writeConnect(connect);

				reflector->m_linkState = DEXTRA_UNLINKING;
			}
		}
	}	
}

void CDExtraHandler::writeHeader(IReflectorCallback* handler, CHeaderData& header, DIRECTION direction)
{
	for (unsigned int i = 0U; i < m_maxReflectors; i++) {
		if (m_reflectors[i] != NULL)
			m_reflectors[i]->writeHeaderInt(handler, header, direction);
	}	
}

void CDExtraHandler::writeAMBE(IReflectorCallback* handler, CAMBEData& data, DIRECTION direction)
{
	for (unsigned int i = 0U; i < m_maxReflectors; i++) {
		if (m_reflectors[i] != NULL)
			m_reflectors[i]->writeAMBEInt(handler, data, direction);
	}	
}

void CDExtraHandler::gatewayUpdate(const std::string& gateway)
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

		CLog::logInfo("Changing IP address of DExtra gateway or reflector %s to %s", reflector->m_reflector.c_str(), updated.toString().c_str());
		reflector->m_peer = CIPEndpoint(updated, peer.getPort());
	}
}

void CDExtraHandler::clock(unsigned int ms)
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

void CDExtraHandler::finalise()
{
	for (unsigned int i = 0U; i < m_maxReflectors; i++)
		delete m_reflectors[i];

	delete[] m_reflectors;
	m_reflectors = NULL;
	m_maxReflectors = 0U;
	m_cache = nullptr;
	m_incoming = NULL;
	m_pool = NULL;
}

void CDExtraHandler::processInt(CHeaderData& header)
{
	std::string     my = header.getMyCall1();
	std::string   rpt1 = header.getRptCall1();
	std::string   rpt2 = header.getRptCall2();
	unsigned int id = header.getId();

	if (m_whiteList != NULL) {
		bool res = m_whiteList->isInList(my);
		if (!res) {
			CLog::logInfo("%s rejected from DExtra as not found in the white list", my.c_str());
			m_dExtraId = 0x00U;
			return;
		}
	}

	if (m_blackList != NULL) {
		bool res = m_blackList->isInList(my);
		if (res) {
			CLog::logInfo("%s rejected from DExtra as found in the black list", my.c_str());
			m_dExtraId = 0x00U;
			return;
		}
	}

	if (m_linkState != DEXTRA_LINKED)
		return;

	switch (m_direction) {
		case DIR_OUTGOING: {
				// Always a repeater connection
				if (m_reflector != rpt2 && m_reflector != rpt1)
					return;

				// If we're already processing, ignore the new header
				if (m_dExtraId != 0x00U)
					return;

				// Write to Header.log if it's enabled
				if (m_headerLogger != NULL)
					m_headerLogger->write("DExtra", header);

				m_dExtraId  = id;
				m_dExtraSeq = 0x00U;
				m_inactivityTimer.start();

				delete m_header;

				m_header = new CHeaderData(header);
				m_header->setCQCQCQ();
				m_header->setFlags(0x00U, 0x00U, 0x00U);

				m_destination->process(*m_header, m_direction, AS_DEXTRA);
			}
			break;

		case DIR_INCOMING:
			if (!m_repeater.empty()) {
				// A repeater connection
				if (m_repeater != rpt2 && m_repeater != rpt1)
					return;

				// If we're already processing, ignore the new header
				if (m_dExtraId != 0x00U)
					return;

				// Write to Header.log if it's enabled
				if (m_headerLogger != NULL)
					m_headerLogger->write("DExtra", header);

				m_dExtraId  = id;
				m_dExtraSeq = 0x00U;
				m_inactivityTimer.start();

				delete m_header;

				m_header = new CHeaderData(header);
				m_header->setCQCQCQ();
				m_header->setFlags(0x00U, 0x00U, 0x00U);

				m_destination->process(*m_header, m_direction, AS_DEXTRA);
			} else {
				// A Dongle connection
				// Check the destination callsign
				m_destination = CRepeaterHandler::findDVRepeater(rpt2);
				if (m_destination == NULL) {
					m_destination = CRepeaterHandler::findDVRepeater(rpt1);
					if (m_destination == NULL)
						return;
				}

				// If we're already processing, ignore the new header
				if (m_dExtraId != 0x00U)
					return;

				// Write to Header.log if it's enabled
				if (m_headerLogger != NULL)
					m_headerLogger->write("DExtra", header);

				m_dExtraId  = id;
				m_dExtraSeq = 0x00U;
				m_inactivityTimer.start();

				delete m_header;

				m_header = new CHeaderData(header);
				m_header->setCQCQCQ();
				m_header->setFlags(0x00U, 0x00U, 0x00U);

				m_destination->process(*m_header, m_direction, AS_DEXTRA);
			}
			break;
	}
}

void CDExtraHandler::processInt(CAMBEData& data)
{
	if (m_linkState != DEXTRA_LINKED)
		return;

	if (m_dExtraId == 0U || m_dExtraId != data.getId())
		return;

	m_pollInactivityTimer.start();
	m_inactivityTimer.start();

	m_dExtraSeq = data.getSeq();

	// Send the header every 21 frames, if we have it
	if (m_dExtraSeq == 0U && m_header != NULL)
		m_destination->process(*m_header, m_direction, AS_DUP);

	// Copy the data to ensure it remains unchanged
	CAMBEData temp(data);

	m_destination->process(temp, m_direction, AS_DEXTRA);

	if (temp.isEnd()) {
		delete m_header;
		m_header = NULL;

		m_dExtraId  = 0x00U;
		m_dExtraSeq = 0x00U;

		m_inactivityTimer.stop();
	}
}

bool CDExtraHandler::processInt(CConnectData& connect, CD_TYPE type)
{
	const auto& peer = connect.getDestination();
	std::string     repeater = connect.getRepeater();

	if (!matches(peer, connect.getMyPort()))
		return false;

	switch (type) {
		case CT_ACK:
			if (m_repeater != repeater)
				return false;

			if (m_linkState == DEXTRA_LINKING) {
				CLog::logInfo("DExtra ACK message received from %s", m_reflector.c_str());

				if (m_direction == DIR_OUTGOING && m_destination != NULL)
					m_destination->linkUp(DP_DEXTRA, m_reflector);

				m_tryTimer.stop();
				m_pollTimer.start();
				m_stateChange = true;
				m_linkState   = DEXTRA_LINKED;
			}

			return false;

		case CT_NAK:
			if (m_repeater != repeater)
				return false;

			if (m_linkState == DEXTRA_LINKING) {
				CLog::logInfo("DExtra NAK message received from %s", m_reflector.c_str());

				if (m_direction == DIR_OUTGOING && m_destination != NULL)
					m_destination->linkRefused(DP_DEXTRA, m_reflector);

				return true;
			}

			return false;

		case CT_UNLINK:
			if (m_reflector != repeater)
				return false;

			if (m_linkState == DEXTRA_LINKED) {
				CLog::logInfo("DExtra disconnect message received from %s", m_reflector.c_str());

				if (m_direction == DIR_OUTGOING && m_destination != NULL)
					m_destination->linkFailed(DP_DEXTRA, m_reflector, false);

				m_stateChange = true;
			}

			return true;

		default:
			return false;
	}
}

void CDExtraHandler::retryLink()
{
	if (m_direction != DIR_OUTGOING)
		return;

	const auto address = m_destination->getReconnectAddress(DP_DEXTRA, m_peer.getAddress());
	if (!address.isValid() || !m_handler->supports(address))
		return;

	m_peer = CIPEndpoint(address, m_peer.getPort());
	CConnectData request(m_repeater, m_reflector, CT_LINK1, m_peer);
	m_handler->writeConnect(request);
}

bool CDExtraHandler::clockInt(unsigned int ms)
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
		m_dExtraId    = 0x00U;
		m_dExtraSeq   = 0x00U;

		switch (m_linkState) {
			case DEXTRA_LINKING:
				CLog::logInfo("DExtra link to %s has failed to connect", m_reflector.c_str());
				break;
			case DEXTRA_LINKED:
				CLog::logInfo("DExtra link to %s has failed (poll inactivity)", m_reflector.c_str());
				break;
			case DEXTRA_UNLINKING:
				CLog::logInfo("DExtra link to %s has failed to disconnect cleanly", m_reflector.c_str());
				break;
			default:
				break;
		}

		if (m_direction == DIR_OUTGOING) {
			bool reconnect = m_destination->linkFailed(DP_DEXTRA, m_reflector, true);
			if (reconnect) {
				retryLink();
				m_linkState = DEXTRA_LINKING;
				m_tryTimer.start(1U);
				m_tryCount = 0U;
				return false;
			}
		}

		return true;
	}

	if (m_pollTimer.isRunning() && m_pollTimer.hasExpired()) {
		if (m_linkState == DEXTRA_LINKED) {
			if (!m_repeater.empty()) {
				std::string callsign = m_repeater;
				callsign[LONG_CALLSIGN_LENGTH - 1U] = ' ';
				CPollData poll(callsign, m_peer);
				m_handler->writePoll(poll);
			} else {
				CPollData poll(m_callsign, m_peer);
				m_handler->writePoll(poll);
			}
		}

		m_pollTimer.start();
	}

	if (m_inactivityTimer.isRunning() && m_inactivityTimer.hasExpired()) {
		delete m_header;
		m_header = NULL;

		m_dExtraId  = 0x00U;
		m_dExtraSeq = 0x00U;

		m_inactivityTimer.stop();
	}

	if (m_linkState == DEXTRA_LINKING) {
		if (m_tryTimer.isRunning() && m_tryTimer.hasExpired()) {
			retryLink();

			unsigned int timeout = calcBackoff();
			m_tryTimer.start(timeout);
		}
	}

	return false;
}

void CDExtraHandler::writeHeaderInt(IReflectorCallback* handler, CHeaderData& header, DIRECTION direction)
{
	if (m_linkState != DEXTRA_LINKED)
		return;

	// Is it link in the right direction
	if (m_direction != direction)
		return;

	// Already in use?
	if (m_dExtraId != 0x00)
		return;

	switch (m_direction) {
		case DIR_OUTGOING:
			if (m_destination == handler) {
				header.setDestination(m_peer);
				m_handler->writeHeader(header);
			}
			break;

		case DIR_INCOMING:
			if (m_repeater.empty() || m_destination == handler) {
				header.setDestination(m_peer);
				m_handler->writeHeader(header);
			}
			break;
	}
}

void CDExtraHandler::writeAMBEInt(IReflectorCallback* handler, CAMBEData& data, DIRECTION direction)
{
	if (m_linkState != DEXTRA_LINKED)
		return;

	// Is it link in the right direction
	if (m_direction != direction)
		return;

	// Already in use?
	if (m_dExtraId != 0x00)
		return;

	switch (m_direction) {
		case DIR_OUTGOING:
			if (m_destination == handler) {
				data.setDestination(m_peer);
				m_handler->writeAMBE(data);
			}
			break;

		case DIR_INCOMING:
			if (m_repeater.empty() || m_destination == handler) {
				data.setDestination(m_peer);
				m_handler->writeAMBE(data);
			}
			break;
	}
}

bool CDExtraHandler::stateChange()
{
	bool stateChange = m_stateChange;

	m_stateChange = false;

	return stateChange;
}

void CDExtraHandler::writeStatus(std::ofstream& file)
{
	for (unsigned int i = 0U; i < m_maxReflectors; i++) {
		CDExtraHandler* reflector = m_reflectors[i];
		if (reflector != NULL) {
			std::string text;

			struct tm* tm = ::gmtime(&reflector->m_time);

			switch (reflector->m_direction) {
				case DIR_OUTGOING:
					if (reflector->m_linkState == DEXTRA_LINKED) {
						text = CStringUtils::string_format("%04d-%02d-%02d %02d:%02d:%02d: DExtra link - Type: Repeater Rptr: %s Refl: %s Dir: Outgoing\n",
							tm->tm_year + 1900, tm->tm_mon + 1, tm->tm_mday, tm->tm_hour, tm->tm_min, tm->tm_sec, 
							reflector->m_repeater.c_str(), reflector->m_reflector.c_str());

						file << text;
					}
					break;

				case DIR_INCOMING:
					if (reflector->m_linkState == DEXTRA_LINKED) {
						if (reflector->m_repeater.empty())
							text = CStringUtils::string_format("%04d-%02d-%02d %02d:%02d:%02d: DExtra link - Type: Dongle User: %s Dir: Incoming\n",
								tm->tm_year + 1900, tm->tm_mon + 1, tm->tm_mday, tm->tm_hour, tm->tm_min, tm->tm_sec, 
								reflector->m_reflector.c_str());
						else
							text = CStringUtils::string_format("%04d-%02d-%02d %02d:%02d:%02d: DExtra link - Type: Repeater Rptr: %s Refl: %s Dir: Incoming\n",
								tm->tm_year + 1900, tm->tm_mon + 1, tm->tm_mday, tm->tm_hour, tm->tm_min, tm->tm_sec, 
								reflector->m_repeater.c_str(), reflector->m_reflector.c_str());

						file << text;
					}
					break;
			}

		}
	}
}

unsigned int CDExtraHandler::calcBackoff()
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
