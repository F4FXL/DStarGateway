/*
 *   Copyright (C) 2010-2013 by Jonathan Naylor G4KLX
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

#include "HBRepeaterProtocolHandler.h"
#include "DStarDefines.h"
#include "Utils.h"
#include "Log.h"

CHBRepeaterProtocolHandler::CHBRepeaterProtocolHandler(const std::string& address, unsigned int port) :
m_socket(address, port),
m_type(RT_NONE),
m_length(0U),
m_sender()
{
	assert(!address.empty());
}

bool CHBRepeaterProtocolHandler::open()
{
	return m_socket.open();
}

bool CHBRepeaterProtocolHandler::writeHeader(CHeaderData& header)
{
	unsigned char buffer[50U];
	const unsigned int length = header.getHBRepeaterData(buffer, sizeof(buffer), true);
	if (length == 0U)
		return false;

#if defined(DUMP_TX)
	CUtils::dump("Sending Header", buffer, length);
	return true;
#else
	return m_socket.write(buffer, length, header.getDestination());
#endif
}

bool CHBRepeaterProtocolHandler::writeAMBE(CAMBEData& data)
{
	unsigned char buffer[30U];
	const unsigned int length = data.getHBRepeaterData(buffer, sizeof(buffer));
	if (length == 0U)
		return false;

#if defined(DUMP_TX)
	CUtils::dump("Sending Data", buffer, length);
	return true;
#else
	return m_socket.write(buffer, length, data.getDestination());
#endif
}

bool CHBRepeaterProtocolHandler::writeDD(CDDData& data)
{
	unsigned char buffer[CDDData::MAX_HB_LENGTH];
	const unsigned int length = data.getHBRepeaterData(buffer, sizeof(buffer));
	if (length == 0U)
		return false;

#if defined(DUMP_TX)
	CUtils::dump("Sending DD Data", buffer, length);
	return true;
#else
	return m_socket.write(buffer, length, data.getDestination());
#endif
}

bool CHBRepeaterProtocolHandler::writeText(CTextData& text)
{
	unsigned char buffer[40U];
	const unsigned int length = text.getHBRepeaterData(buffer, sizeof(buffer));
	if (length == 0U)
		return false;

#if defined(DUMP_TX)
	CUtils::dump("Sending Text", buffer, length);
	return true;
#else
	return m_socket.write(buffer, length, text.getDestination());
#endif
}

bool CHBRepeaterProtocolHandler::writeStatus(CStatusData& status)
{
	unsigned char buffer[30U];
	const unsigned int length = status.getHBRepeaterData(buffer, sizeof(buffer));
	if (length == 0U)
		return false;

#if defined(DUMP_TX)
	CUtils::dump("Sending Status", buffer, length);
	return true;
#else
	return m_socket.write(buffer, length, status.getDestination());
#endif
}

REPEATER_TYPE CHBRepeaterProtocolHandler::read()
{
	bool res = true;

	// Loop until we have no more data from the socket or we have data for the higher layers
	while (res)
		res = readPackets();

	return m_type;
}

bool CHBRepeaterProtocolHandler::readPackets()
{
	m_type = RT_NONE;

	const int length = m_socket.read(m_buffer, sizeof(m_buffer), m_sender);
	if (length <= 0)
		return false;

	m_length = static_cast<unsigned int>(length);
	if (m_sender.getPort() == 0U || m_length < 5U || m_length > CDDData::MAX_HB_LENGTH)
		return true;
	if (::memcmp(m_buffer, "DSRP", 4U) != 0)
		return true;

	// Check the minimum decoder sizes before dispatch. End frames can be longer.
	switch (m_buffer[4]) {
	case 0x0AU:
		if (m_length > 5U)
			m_type = RT_POLL;
		break;
	case 0x20U:
	case 0x22U:
		if (m_length >= 49U)
			m_type = m_buffer[4] == 0x20U ? RT_HEADER : RT_BUSY_HEADER;
		break;
	case 0x21U:
	case 0x23U:
		if (m_length >= 21U)
			m_type = m_buffer[4] == 0x21U ? RT_AMBE : RT_BUSY_AMBE;
		break;
	case 0x24U:
		if (m_length >= 60U)
			m_type = RT_DD;
		break;
	default:
		CUtils::dump("Unknown packet from the repeater", m_buffer, m_length);
		break;
	}

	return m_type == RT_NONE;
}

CPollData* CHBRepeaterProtocolHandler::readPoll()
{
	if (m_type != RT_POLL)
		return NULL;

	// Some controllers omit the trailing NUL. Never read beyond this poll.
	std::string text(reinterpret_cast<const char*>(m_buffer + 5U), m_length - 5U);
	const auto end = text.find('\0');
	if (end != std::string::npos)
		text.resize(end);

	return new CPollData(text, m_sender, m_socket.getPort());
}

CHeaderData* CHBRepeaterProtocolHandler::readHeader()
{
	if (m_type != RT_HEADER)
		return NULL;

	CHeaderData* header = new CHeaderData;

	bool res = header->setHBRepeaterData(m_buffer, m_length, true, m_sender);
	if (!res) {
		CLog::logError("Invalid checksum from the repeater");
		delete header;
		return NULL;
	}

	return header;
}

CAMBEData* CHBRepeaterProtocolHandler::readAMBE()
{
	if (m_type != RT_AMBE)
		return NULL;

	CAMBEData* data = new CAMBEData;

	bool res = data->setHBRepeaterData(m_buffer, m_length, m_sender);
	if (!res) {
		CLog::logError("Invalid AMBE data from the repeater");
		delete data;
		return NULL;
	}

	return data;
}

CHeaderData* CHBRepeaterProtocolHandler::readBusyHeader()
{
	if (m_type != RT_BUSY_HEADER)
		return NULL;

	CHeaderData* header = new CHeaderData;

	bool res = header->setHBRepeaterData(m_buffer, m_length, true, m_sender);
	if (!res) {
		CLog::logError("Invalid checksum from the repeater");
		delete header;
		return NULL;
	}

	return header;
}

CAMBEData* CHBRepeaterProtocolHandler::readBusyAMBE()
{
	if (m_type != RT_BUSY_AMBE)
		return NULL;

	CAMBEData* data = new CAMBEData;

	bool res = data->setHBRepeaterData(m_buffer, m_length, m_sender);
	if (!res) {
		CLog::logError("Invalid AMBE data from the repeater");
		delete data;
		return NULL;
	}

	return data;
}

CHeardData* CHBRepeaterProtocolHandler::readHeard()
{
	return NULL;
}

CDDData* CHBRepeaterProtocolHandler::readDD()
{
	if (m_type != RT_DD)
		return NULL;

	CDDData* data = new CDDData;

	bool res = data->setHBRepeaterData(m_buffer, m_length, m_sender);
	if (!res) {
		CLog::logError("Invalid DD data from the repeater");
		delete data;
		return NULL;
	}

	return data;
}

void CHBRepeaterProtocolHandler::close()
{
	m_type = RT_NONE;
	m_socket.close();
}
