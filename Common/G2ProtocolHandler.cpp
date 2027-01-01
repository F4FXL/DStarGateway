/*
 *   Copyright (C) 2010,2011,2013 by Jonathan Naylor G4KLX
 *   Copyright (c) 2017-2018 by Thomas A. Early N7TAE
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

#include "G2ProtocolHandler.h"
#include "Utils.h"

// #define	DUMP_TX

CG2ProtocolHandler::CG2ProtocolHandler(CUDPReaderWriter* socket, const CIPEndpoint& destination, unsigned int bufferSize) :
m_socket(socket),
m_type(GT_NONE),
m_buffer(nullptr),
m_bufferSize(bufferSize),
m_length(0U),
m_address(destination),
m_inactivityTimer(1000U, INACTIVITY_SECONDS),
m_id(0U)
{
	m_inactivityTimer.start();
	m_buffer = new unsigned char[bufferSize];
	::memset(m_buffer, 0, bufferSize);
}

CG2ProtocolHandler::~CG2ProtocolHandler()
{
	delete[] m_buffer;
}

bool CG2ProtocolHandler::writeHeader(const CHeaderData& header)
{
	unsigned char buffer[60U];
	const unsigned int length = header.getG2Data(buffer, sizeof(buffer), true);
	if (length == 0U)
		return false;

#if defined(DUMP_TX)
	CUtils::dump("Sending Header", buffer, length);
#endif

	m_inactivityTimer.start();
	assert(header.getDestination().getAddress() == m_address.getAddress());

	for (unsigned int i = 0U; i < 5U; i++) {
		bool res = m_socket->write(buffer, length, m_address);
		if (!res)
			return false;
	}

	return true;
}

bool CG2ProtocolHandler::writeAMBE(const CAMBEData& data)
{
	unsigned char buffer[40U];
	const unsigned int length = data.getG2Data(buffer, sizeof(buffer));
	if (length == 0U)
		return false;

#if defined(DUMP_TX)
	CUtils::dump("Sending Data", buffer, length);
#endif

	m_inactivityTimer.start();
	assert(data.getDestination().getAddress() == m_address.getAddress());
	return m_socket->write(buffer, length, m_address);
}

G2_TYPE CG2ProtocolHandler::getFrameType(const unsigned char* buffer, int length)
{
	if (buffer == nullptr || length < 27 || ::memcmp(buffer, "DSVT", 4U) != 0)
		return GT_NONE;

	if ((buffer[14] & 0x80U) != 0U)
		return length >= 56 ? GT_HEADER : GT_NONE;

	return GT_AMBE;
}

bool CG2ProtocolHandler::setBuffer(unsigned char * buffer, int length)
{
	m_type = GT_NONE;
	if (length <= 0 || static_cast<unsigned int>(length) > m_bufferSize)
		return true;

	m_type = getFrameType(buffer, length);
	if (m_type == GT_NONE)
		return true;

	m_length = static_cast<unsigned int>(length);
	::memcpy(m_buffer, buffer, m_length);
	if (m_type == GT_HEADER)
		m_id = 0U;

	return false;
}

CHeaderData* CG2ProtocolHandler::readHeader()
{
	m_inactivityTimer.start();
	if (m_type != GT_HEADER || m_id != 0U)
		return nullptr;

	m_type = GT_NONE; // Header data has been consumed, reset our status
	CHeaderData* header = new CHeaderData;

	// G2 checksums are unreliable
	bool res = header->setG2Data(m_buffer, m_length, false, m_address);
	if (!res) {
		delete header;
		return nullptr;
	}

	m_id = header->getId();// remember the id so we do not read it duplicate

	return header;
}

CAMBEData* CG2ProtocolHandler::readAMBE()
{
	m_inactivityTimer.start();
	if (m_type != GT_AMBE)
		return NULL;

	m_type = GT_NONE; // Ambe data has been consumed, reset our status
	CAMBEData* data = new CAMBEData;

	bool res = data->setG2Data(m_buffer, m_length, m_address);
	if (!res) {
		delete data;
		return NULL;
	}

	if(data->isEnd())
		m_id = 0U;

	return data;
}

