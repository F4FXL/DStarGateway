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

#include "DPlusProtocolHandler.h"
#include <cstring>
#include "Log.h"
#include "DStarDefines.h"
#include "Utils.h"

// #define	DUMP_TX

const unsigned int BUFFER_LENGTH = 1000U;

CDPlusProtocolHandler::CDPlusProtocolHandler(unsigned int port, const std::string& addr, const std::string& addr6) :
m_socket(addr, addr6, port),
m_type(DP_NONE),
m_buffer(NULL),
m_length(0U),
m_sender()
{
	m_buffer = new unsigned char[BUFFER_LENGTH];
}

CDPlusProtocolHandler::~CDPlusProtocolHandler()
{
	delete[] m_buffer;
}

bool CDPlusProtocolHandler::open()
{
	return m_socket.openWithIPv4Fallback(IPV6_SOURCE_PREFER_PUBLIC);
}

unsigned int CDPlusProtocolHandler::getPort() const
{
	return m_socket.getPort();
}

bool CDPlusProtocolHandler::supports(const CIPAddress& address) const
{
	return (address.isIPv4() && m_socket.isIPv4Open()) || (address.isIPv6() && m_socket.isIPv6Open());
}

bool CDPlusProtocolHandler::writeHeader(const CHeaderData& header)
{
	unsigned char buffer[60U];
	const unsigned int length = header.getDPlusData(buffer, sizeof(buffer), true);
	if (length == 0U)
		return false;

#if defined(DUMP_TX)
	CUtils::dump("Sending Header", buffer, length);
#endif

	for (unsigned int i = 0U; i < 5U; i++) {
		bool res = m_socket.write(buffer, length, header.getDestination());
		if (!res)
			return false;
	}

	return true;
}

bool CDPlusProtocolHandler::writeAMBE(const CAMBEData& data)
{
	unsigned char buffer[40U];
	const unsigned int length = data.getDPlusData(buffer, sizeof(buffer));
	if (length == 0U)
		return false;

#if defined(DUMP_TX)
	CUtils::dump("Sending Data", buffer, length);
#endif

	return m_socket.write(buffer, length, data.getDestination());
}

bool CDPlusProtocolHandler::writePoll(const CPollData& poll)
{
	unsigned char buffer[10U];
	const unsigned int length = poll.getDPlusData(buffer, sizeof(buffer));
	if (length == 0U)
		return false;

#if defined(DUMP_TX)
	CUtils::dump("Sending Poll", buffer, length);
#endif

	return m_socket.write(buffer, length, poll.getDestination());
}

bool CDPlusProtocolHandler::writeConnect(const CConnectData& connect)
{
	unsigned char buffer[40U];
	const unsigned int length = connect.getDPlusData(buffer, sizeof(buffer));
	if (length == 0U)
		return false;

#if defined(DUMP_TX)
	CUtils::dump("Sending Connect", buffer, length);
#endif

	return m_socket.write(buffer, length, connect.getDestination());
}

void CDPlusProtocolHandler::traverseNat(const std::string& address, unsigned int remotePort)
{
	if (remotePort == 0U || remotePort > UINT16_MAX)
		return;

	const unsigned char buffer = 0x00U;
	for (const auto& candidate : CIPAddress::resolve(address)) {
		if (!supports(candidate))
			continue;
		const CIPEndpoint peer(candidate, remotePort);
		CLog::logInfo("DPlus Punching hole to %s", peer.toString().c_str());
		if (m_socket.write(&buffer, 1U, peer))
			return;
	}
}

DPLUS_TYPE CDPlusProtocolHandler::read()
{
	bool res = true;

	// Loop until we have no more data from the socket or we have data for the higher layers
	while (res)
		res = readPackets();

	return m_type;
}

bool CDPlusProtocolHandler::readPackets()
{
	m_type = DP_NONE;

	// No more data?
	int length = m_socket.read(m_buffer, BUFFER_LENGTH, m_sender);
	if (length <= 0)
		return false;

	m_length = length;
	if (m_sender.getPort() == 0U || m_buffer[0] != m_length)
		return true;

	switch (m_length) {
		case 3U:
			m_type = DP_POLL;
			break;
		case 5U:
			if (m_buffer[4] > 1U)
				return true;
			m_type = DP_CONNECT;
			break;
		case 8U:
		case 28U:
			m_type = DP_CONNECT;
			break;
		case 29U:
		case 32U:
		case 58U:
			if (m_buffer[1] != 0x80 || ::memcmp(m_buffer + 2U, "DSVT", 4U) != 0)
				return true;
			m_type = m_length == 58U ? DP_HEADER : DP_AMBE;
			break;
		default:
			return true;
	}
	return false;
}

CHeaderData* CDPlusProtocolHandler::readHeader()
{
	if (m_type != DP_HEADER)
		return NULL;

	CHeaderData* header = new CHeaderData;

	// DPlus checksums are unreliable
	bool res = header->setDPlusData(m_buffer, m_length, false, m_sender, getPort());
	if (!res) {
		delete header;
		return NULL;
	}

	return header;
}

CAMBEData* CDPlusProtocolHandler::readAMBE()
{
	if (m_type != DP_AMBE)
		return NULL;

	CAMBEData* data = new CAMBEData;

	bool res = data->setDPlusData(m_buffer, m_length, m_sender, getPort());
	if (!res) {
		delete data;
		return NULL;
	}

	return data;
}

CPollData* CDPlusProtocolHandler::readPoll()
{
	if (m_type != DP_POLL)
		return NULL;

	CPollData* poll = new CPollData;

	bool res = poll->setDPlusData(m_buffer, m_length, m_sender, getPort());
	if (!res) {
		delete poll;
		return NULL;
	}

	return poll;
}

CConnectData* CDPlusProtocolHandler::readConnect()
{
	if (m_type != DP_CONNECT)
		return NULL;

	CConnectData* connect = new CConnectData;

	bool res = connect->setDPlusData(m_buffer, m_length, m_sender, getPort());
	if (!res) {
		delete connect;
		return NULL;
	}

	return connect;
}

void CDPlusProtocolHandler::close()
{
	m_socket.close();
}
