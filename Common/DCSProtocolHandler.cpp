/*
 *   Copyright (C) 2012,2013 by Jonathan Naylor G4KLX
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

#include "DCSProtocolHandler.h"
#include "Utils.h"

// #define	DUMP_TX

const unsigned int BUFFER_LENGTH = 2000U;

CDCSProtocolHandler::CDCSProtocolHandler(unsigned int port, const std::string& addr, const std::string& addr6) :
m_socket(addr, addr6, port),
m_type(DC_NONE),
m_buffer(NULL),
m_length(0U),
m_sender()
{
	m_buffer = new unsigned char[BUFFER_LENGTH];
}

CDCSProtocolHandler::~CDCSProtocolHandler()
{
	delete[] m_buffer;
}

bool CDCSProtocolHandler::open()
{
	return m_socket.openWithIPv4Fallback();
}

unsigned int CDCSProtocolHandler::getPort() const
{
	return m_socket.getPort();
}

bool CDCSProtocolHandler::supports(const CIPAddress& address) const
{
	return (address.isIPv4() && m_socket.isIPv4Open()) || (address.isIPv6() && m_socket.isIPv6Open());
}

bool CDCSProtocolHandler::writeData(const CAMBEData& data)
{
	unsigned char buffer[100U];
	const unsigned int length = data.getDCSData(buffer, sizeof(buffer));
	if (length == 0U)
		return false;

#if defined(DUMP_TX)
	CUtils::dump("Sending Data", buffer, length);
#endif

	return m_socket.write(buffer, length, data.getDestination());
}

bool CDCSProtocolHandler::writePoll(const CPollData& poll)
{
	unsigned char buffer[25U];
	const unsigned int length = poll.getDCSData(buffer, sizeof(buffer));
	if (length == 0U)
		return false;

#if defined(DUMP_TX)
	CUtils::dump("Sending Poll", buffer, length);
#endif

	return m_socket.write(buffer, length, poll.getDestination());
}

bool CDCSProtocolHandler::writeConnect(const CConnectData& connect)
{
	unsigned char buffer[520U];
	const unsigned int length = connect.getDCSData(buffer, sizeof(buffer));
	if (length == 0U)
		return false;

#if defined(DUMP_TX)
	CUtils::dump("Sending Connect", buffer, length);
#endif

	return m_socket.write(buffer, length, connect.getDestination());
}

DCS_TYPE CDCSProtocolHandler::read()
{
	bool res = true;

	// Loop until we have no more data from the socket or we have data for the higher layers
	while (res)
		res = readPackets();

	return m_type;
}

bool CDCSProtocolHandler::readPackets()
{
	m_type = DC_NONE;

	// No more data?
	int length = m_socket.read(m_buffer, BUFFER_LENGTH, m_sender);
	if (length <= 0)
		return false;

	m_length = length;
	if (m_length < 14U || m_sender.getPort() == 0U)
		return true;

	if (m_buffer[0] == '0' && m_buffer[1] == '0' && m_buffer[2] == '0' && m_buffer[3] == '1') {
		if (m_length == 100U) {
			m_type = DC_DATA;
			return false;
		}
	} else if (m_buffer[0] == 'E' && m_buffer[1] == 'E' && m_buffer[2] == 'E' && m_buffer[3] == 'E') {
		// CUtils::dump("Status data", m_buffer, m_length);
		return true;
	} else {
		switch (m_length) {
			case 17U:
			case 22U:
				m_type = DC_POLL;
				return false;
			case 14U:
			case 19U:
			case 519U:
				m_type = DC_CONNECT;
				return false;
			case 35U:
				// CUtils::dump("Status data", m_buffer, m_length);
				return true;
			default:
				break;
		}
	}

	// An unknown type
	// CUtils::dump("Unknown packet type from DCS", m_buffer, m_length);
	return true;
}

CAMBEData* CDCSProtocolHandler::readData()
{
	if (m_type != DC_DATA)
		return NULL;

	CAMBEData* data = new CAMBEData;

	bool res = data->setDCSData(m_buffer, m_length, m_sender, getPort());
	if (!res) {
		delete data;
		return NULL;
	}

	return data;
}

CPollData* CDCSProtocolHandler::readPoll()
{
	if (m_type != DC_POLL)
		return NULL;

	CPollData* poll = new CPollData;

	bool res = poll->setDCSData(m_buffer, m_length, m_sender, getPort());
	if (!res) {
		delete poll;
		return NULL;
	}

	return poll;
}

CConnectData* CDCSProtocolHandler::readConnect()
{
	if (m_type != DC_CONNECT)
		return NULL;

	CConnectData* connect = new CConnectData;

	bool res = connect->setDCSData(m_buffer, m_length, m_sender, getPort());
	if (!res) {
		delete connect;
		return NULL;
	}

	return connect;
}

void CDCSProtocolHandler::close()
{
	m_socket.close();
}
