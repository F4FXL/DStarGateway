/*
 *   Copyright (C) 2010,2011 by Jonathan Naylor G4KLX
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

#pragma once

#include "UDPReaderWriter.h"
#include "DStarDefines.h"
#include "HeaderData.h"
#include "AMBEData.h"
#include "IPEndpoint.h"
#include "Timer.h"

enum G2_TYPE {
	GT_NONE,
	GT_HEADER,
	GT_AMBE
};

class CG2ProtocolHandler {
public:
	static constexpr unsigned int INACTIVITY_SECONDS = 29U;

	CG2ProtocolHandler(CUDPReaderWriter* socket, const CIPEndpoint& destination, unsigned int bufferSize);
	~CG2ProtocolHandler();

	bool open();

	bool writeHeader(const CHeaderData& header);
	bool writeAMBE(const CAMBEData& data);

	CHeaderData* readHeader();
	CAMBEData*   readAMBE();

	const CIPEndpoint& getDestination() const { return m_address; }
	G2_TYPE getType() { return m_type; }

	void markReceived() { m_received = true; m_inactivityTimer.start(); }
	bool hasReceived() const { return m_received; }
	static G2_TYPE getFrameType(const unsigned char* buffer, int length);
	// Return true to skip an invalid datagram and continue reading.
	bool setBuffer(unsigned char * buffer, int length);

	void clock(unsigned int ms) { m_inactivityTimer.clock(ms); }
	bool isInactive() { return m_inactivityTimer.hasExpired(); }

private:
	CUDPReaderWriter * m_socket;
	G2_TYPE          m_type;
	unsigned char*   m_buffer;
	const unsigned int m_bufferSize;
	unsigned int     m_length;
	CIPEndpoint m_address;
	bool m_received{false};
	CTimer m_inactivityTimer;
	unsigned int m_id;

	bool readPackets();
};
