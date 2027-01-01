/*
 *   Copyright (C) 2013 by Jonathan Naylor G4KLX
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

#include "CCSProtocolHandler.h"

#include "Utils.h"

// #define	DUMP_TX

const unsigned int BUFFER_LENGTH = 2000U;

CCCSProtocolHandler::CCCSProtocolHandler(unsigned int port, const std::string& addr) :
m_socket(addr, port),
m_buffer(new unsigned char[BUFFER_LENGTH])
{
}

CCCSProtocolHandler::CCCSProtocolHandler(unsigned int port, const std::string& addr, const std::string& addr6) :
m_socket(addr, addr6, port),
m_buffer(new unsigned char[BUFFER_LENGTH])
{
}

CCCSProtocolHandler::~CCCSProtocolHandler()
{
	delete[] m_buffer;
}

bool CCCSProtocolHandler::open()
{
	return m_socket.openWithIPv4Fallback();
}

unsigned int CCCSProtocolHandler::getPort() const
{
	return m_socket.getPort();
}

bool CCCSProtocolHandler::writeData(const CAMBEData& data)
{
	unsigned char buffer[100U];
	const unsigned int length = data.getCCSData(buffer, sizeof(buffer));
	if (length == 0U)
		return false;

#if defined(DUMP_TX)
	CUtils::dump("Sending Data", buffer, length);
#endif

	return m_socket.write(buffer, length, data.getDestination());
}

bool CCCSProtocolHandler::writePoll(const CPollData& poll)
{
	unsigned char buffer[30U];
	const unsigned int length = poll.getCCSData(buffer, sizeof(buffer));
	if (length == 0U)
		return false;

#if defined(DUMP_TX)
	CUtils::dump("Sending Poll", buffer, length);
#endif

	return m_socket.write(buffer, length, poll.getDestination());
}

bool CCCSProtocolHandler::writeHeard(const CHeardData& heard)
{
	unsigned char buffer[100U];
	const unsigned int length = heard.getCCSData(buffer, sizeof(buffer));
	if (length == 0U)
		return false;

#if defined(DUMP_TX)
	CUtils::dump("Sending Heard", buffer, length);
#endif

	return m_socket.write(buffer, length, heard.getDestination());
}

bool CCCSProtocolHandler::writeConnect(const CConnectData& connect)
{
	unsigned char buffer[40U];
	const unsigned int length = connect.getCCSData(buffer, sizeof(buffer));
	if (length == 0U)
		return false;

#if defined(DUMP_TX)
	CUtils::dump("Sending Connect", buffer, length);
#endif

	return m_socket.write(buffer, length, connect.getDestination());
}

bool CCCSProtocolHandler::writeMisc(const CCCSData& data)
{
	unsigned char buffer[140U];
	const unsigned int length = data.getCCSData(buffer, sizeof(buffer));
	if (length == 0U)
		return false;

#if defined(DUMP_TX)
	CUtils::dump("Sending Misc", buffer, length);
#endif

	return m_socket.write(buffer, length, data.getDestination());
}

CCS_TYPE CCCSProtocolHandler::read()
{
	bool res = true;

	// Loop until we have no more data from the socket or we have data for the higher layers
	while (res)
		res = readPackets();

	return m_type;
}

bool CCCSProtocolHandler::readPackets()
{
	m_type = CT_NONE;

	// No more data?
	int length = m_socket.read(m_buffer, BUFFER_LENGTH, m_sender);
	if (length <= 0)
		return false;

	if (m_sender.getPort() == 0U)
		return true;

	m_length = length;

	if (m_length == 100U && m_buffer[0] == '0' && m_buffer[1] == '0' && m_buffer[2] == '0' && m_buffer[3] == '1') {
		m_type = CT_DATA;
		return false;
	} else if (m_length >= 3U && m_buffer[0] == 'L' && m_buffer[1] == 'L' && m_buffer[2] == 'L') {
		return true;
	} else {
		switch (m_length) {
			case 14U:
				m_type = CT_CONNECT;
				return false;
			case 25U:
				m_type = CT_POLL;
				return false;
			case 100U:
			case 20U:
			case 17U:
				m_type = CT_MISC;
				return false;
			case 39U:
				return true;
			default:
				break;
		}
	}

	// An unknown type
	CUtils::dump("Unknown packet type from CCS", m_buffer, m_length);

	return true;
}

CAMBEData* CCCSProtocolHandler::readData()
{
	if (m_type != CT_DATA)
		return NULL;

	CAMBEData* data = new CAMBEData;

	bool res = data->setCCSData(m_buffer, m_length, m_sender, getPort());
	if (!res) {
		delete data;
		return NULL;
	}

	return data;
}

CConnectData* CCCSProtocolHandler::readConnect()
{
	if (m_type != CT_CONNECT)
		return NULL;

	CConnectData* connect = new CConnectData;

	bool res = connect->setCCSData(m_buffer, m_length, m_sender, getPort());
	if (!res) {
		delete connect;
		return NULL;
	}

	return connect;
}

CPollData* CCCSProtocolHandler::readPoll()
{
	if (m_type != CT_POLL)
		return NULL;

	CPollData* poll = new CPollData;

	bool res = poll->setCCSData(m_buffer, m_length, m_sender, getPort());
	if (!res) {
		delete poll;
		return NULL;
	}

	return poll;
}

CCCSData* CCCSProtocolHandler::readMisc()
{
	if (m_type != CT_MISC)
		return NULL;

	CCCSData* data = new CCCSData;

	bool res = data->setCCSData(m_buffer, m_length, m_sender, getPort());
	if (!res) {
		delete data;
		return NULL;
	}

	return data;
}

void CCCSProtocolHandler::close()
{
	m_socket.close();
}
