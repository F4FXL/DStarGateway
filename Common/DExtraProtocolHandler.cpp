/*
 *   Copyright (C) 2010-2013 by Jonathan Naylor G4KLX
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

#include "DExtraProtocolHandler.h"
#include "Log.h"
#include "Utils.h"

// #define	DUMP_TX

const unsigned int BUFFER_LENGTH = 1000U;

CDExtraProtocolHandler::CDExtraProtocolHandler(unsigned int port, const std::string& addr, const std::string& addr6) :
m_socket(addr, addr6, port),
m_type(DE_NONE),
m_buffer(NULL),
m_length(0U),
m_sender()
{
	m_buffer = new unsigned char[BUFFER_LENGTH];
}

CDExtraProtocolHandler::~CDExtraProtocolHandler()
{
	delete[] m_buffer;
}

bool CDExtraProtocolHandler::open()
{
	return m_socket.openWithIPv4Fallback(IPV6_SOURCE_PREFER_PUBLIC);
}

unsigned int CDExtraProtocolHandler::getPort() const
{
	return m_socket.getPort();
}

bool CDExtraProtocolHandler::supports(const CIPAddress& address) const
{
	return (address.isIPv4() && m_socket.isIPv4Open()) || (address.isIPv6() && m_socket.isIPv6Open());
}

bool CDExtraProtocolHandler::writeHeader(const CHeaderData& header)
{
	unsigned char buffer[60U];
	const unsigned int length = header.getDExtraData(buffer, sizeof(buffer), true);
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

bool CDExtraProtocolHandler::writeAMBE(const CAMBEData& data)
{
	unsigned char buffer[40U];
	const unsigned int length = data.getDExtraData(buffer, sizeof(buffer));
	if (length == 0U)
		return false;

#if defined(DUMP_TX)
	CUtils::dump("Sending Data", buffer, length);
#endif

	return m_socket.write(buffer, length, data.getDestination());
}

bool CDExtraProtocolHandler::writePoll(const CPollData& poll)
{
	unsigned char buffer[20U];
	const unsigned int length = poll.getDExtraData(buffer, sizeof(buffer));
	if (length == 0U)
		return false;

#if defined(DUMP_TX)
	CUtils::dump("Sending Poll", buffer, length);
#endif

	return m_socket.write(buffer, length, poll.getDestination());
}

bool CDExtraProtocolHandler::writeConnect(const CConnectData& connect)
{
	unsigned char buffer[20U];
	const unsigned int length = connect.getDExtraData(buffer, sizeof(buffer));
	if (length == 0U)
		return false;

#if defined(DUMP_TX)
	CUtils::dump("Sending Connect", buffer, length);
#endif

	for (unsigned int i = 0U; i < 2U; i++) {
		bool res = m_socket.write(buffer, length, connect.getDestination());
		if (!res)
			return false;
	}

	return true;
}

void CDExtraProtocolHandler::traverseNat(const std::string& address, unsigned int remotePort)
{
	if (remotePort == 0U || remotePort > UINT16_MAX)
		return;

	const unsigned char buffer = 0x00U;
	for (const auto& candidate : CIPAddress::resolve(address)) {
		if (!supports(candidate))
			continue;
		const CIPEndpoint peer(candidate, remotePort);
		CLog::logInfo("DExtra Punching hole to %s", peer.toString().c_str());
		if (m_socket.write(&buffer, 1U, peer))
			return;
	}
}

DEXTRA_TYPE CDExtraProtocolHandler::read()
{
	bool res = true;

	// Loop until we have no more data from the socket or we have data for the higher layers
	while (res)
		res = readPackets();

	return m_type;
}

bool CDExtraProtocolHandler::readPackets()
{
	m_type = DE_NONE;

	// No more data?
	int length = m_socket.read(m_buffer, BUFFER_LENGTH, m_sender);
	if (length <= 0)
		return false;

	m_length = length;
	if (m_length < 9U || m_sender.getPort() == 0U)
		return true;

	if (m_buffer[0] != 'D' || m_buffer[1] != 'S' || m_buffer[2] != 'V' || m_buffer[3] != 'T') {
		switch (m_length) {
			case 9U:
				m_type = DE_POLL;
				return false;
			case 11U:
			case 14U:
				m_type = DE_CONNECT;
				return false;
			default:
				return true;
		}
	} else {
		if (m_length >= 56U && m_buffer[14] == 0x80)
			m_type = DE_HEADER;
		else if (m_length >= 27U && m_buffer[14] != 0x80)
			m_type = DE_AMBE;
		else
			return true;

		return false;
	}
}

CHeaderData* CDExtraProtocolHandler::readHeader()
{
	if (m_type != DE_HEADER)
		return NULL;

	CHeaderData* header = new CHeaderData;

	// DExtra checksums are unreliable
	bool res = header->setDExtraData(m_buffer, m_length, false, m_sender, getPort());
	if (!res) {
		delete header;
		return NULL;
	}

	return header;
}

CAMBEData* CDExtraProtocolHandler::readAMBE()
{
	if (m_type != DE_AMBE)
		return NULL;

	CAMBEData* data = new CAMBEData;

	bool res = data->setDExtraData(m_buffer, m_length, m_sender, getPort());
	if (!res) {
		delete data;
		return NULL;
	}

	return data;
}

CPollData* CDExtraProtocolHandler::readPoll()
{
	if (m_type != DE_POLL)
		return NULL;

	CPollData* poll = new CPollData;

	bool res = poll->setDExtraData(m_buffer, m_length, m_sender, getPort());
	if (!res) {
		delete poll;
		return NULL;
	}

	return poll;
}

CConnectData* CDExtraProtocolHandler::readConnect()
{
	if (m_type != DE_CONNECT)
		return NULL;

	CConnectData* connect = new CConnectData;

	bool res = connect->setDExtraData(m_buffer, m_length, m_sender, getPort());
	if (!res) {
		delete connect;
		return NULL;
	}

	return connect;
}

void CDExtraProtocolHandler::close()
{
	m_socket.close();
}
