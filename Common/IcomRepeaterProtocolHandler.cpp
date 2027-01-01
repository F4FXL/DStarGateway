/*
 *   Copyright (C) 2010-2014 by Jonathan Naylor G4KLX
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

#include "IcomRepeaterProtocolHandler.h"
#include "CCITTChecksum.h"
#include "DStarDefines.h"
#include "Utils.h"
#include "Log.h"
#include <chrono>

// Allow space for a big DD packet
const unsigned int BUFFER_LENGTH = 60U + CDDData::MAX_FRAME_LENGTH;

const unsigned int QUEUE_LENGTH  = 50U;

const unsigned int LOOP_DELAY    = 5UL;
const unsigned int LOOP_TICKS    = 200U;

CIcomRepeaterProtocolHandler::CIcomRepeaterProtocolHandler(const std::string& address, unsigned int port, const std::string& icomAddress, unsigned int icomPort) :
CThread("Icom Protocol Handler"),
m_socket(address, port),
m_controller(CIPAddress(icomAddress), icomPort),
m_over1(false),
m_seqNo(0U),
m_tries(0U),
m_ackQueue(NULL),
m_killed(false),
m_type(RT_NONE),
m_buffer(NULL),
m_rptrQueue(QUEUE_LENGTH),
m_gwyQueue(QUEUE_LENGTH),
m_retryTimer(LOOP_TICKS, 0U, 200U)		// 200ms
{
	assert(!icomAddress.empty());
	assert(!address.empty());
	assert(icomPort > 0U);

	m_buffer = new unsigned char[BUFFER_LENGTH];

	auto now = ::time(NULL);
	::srand(now);
}

CIcomRepeaterProtocolHandler::~CIcomRepeaterProtocolHandler()
{
	while (!m_gwyQueue.empty()) {
		CDataQueue* dq = m_gwyQueue.getData();
		free(dq);
	}

	while (!m_rptrQueue.empty()) {
		CDataQueue* dq = m_rptrQueue.getData();
		free(dq);
	}

	free(m_ackQueue);
	delete[] m_buffer;
}

void CIcomRepeaterProtocolHandler::setCount(unsigned int count)
{
	m_over1 = count > 1U;
}

bool CIcomRepeaterProtocolHandler::open()
{
	bool ret = m_socket.open();
	if (!ret)
		return false;

	unsigned char buffer[10U];

	buffer[0U] = 'I';
	buffer[1U] = 'N';
	buffer[2U] = 'I';
	buffer[3U] = 'T';
	buffer[4U] = 0x00;
	buffer[5U] = 0x00;
	buffer[6U] = 0x73;
	buffer[7U] = 0x00;
	buffer[8U] = 0x00;
	buffer[9U] = 0x00;

	ret = m_socket.write(buffer, 10U, m_controller);
	if (!ret) {
		m_socket.close();
		return false;
	}

	// Wait for a reply from the RP2C
	const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(10);
	while (std::chrono::steady_clock::now() < deadline) {
		CIPEndpoint sender;
		int length = m_socket.read(m_buffer, BUFFER_LENGTH, sender);

		if (length == 10 && sender == m_controller && m_buffer[0U] == 'I' && m_buffer[1U] == 'N' && m_buffer[2U] == 'I' && m_buffer[3U] == 'T' && m_buffer[6U] == 0x72 && m_buffer[7U] == 0x00) {
			m_seqNo = m_buffer[4U] * 256U + m_buffer[5U] + 1U;
			CLog::logInfo("Initial sequence number from the RP2C is %u", m_seqNo);

			// Start the thread
			Create();
			Run();

			return true;
		}

		Sleep(1);
	}

	m_socket.close();

	CLog::logError("No reply from the RP2C for 10 seconds, aborting");

	return false;
}

void* CIcomRepeaterProtocolHandler::Entry()
{
	CLog::logInfo("Starting the Icom Controller thread");

#ifndef DEBUG_DSTARGW
	try {
#endif
		while (!m_killed) {
			sendGwyPackets();

			Sleep(LOOP_DELAY);

			readIcomPackets();

			m_retryTimer.clock();
		}
#ifndef DEBUG_DSTARGW
	}
	catch (std::exception& e) {
		std::string message(e.what());
		CLog::logError("Exception raised in the Icom Controller thread - \"%s\"", message.c_str());
		throw;
	}
	catch (...) {
		CLog::logError("Unknown exception raised in the Icom Controller thread");
		throw;
	}
#endif

	CLog::logInfo("Stopping the Icom Controller thread");

	m_socket.close();

	return NULL;
}

bool CIcomRepeaterProtocolHandler::writeHeader(CHeaderData& header)
{
	CDataQueue* dq = new CDataQueue(new CHeaderData(header));

	m_gwyQueue.addData(dq);

	return true;
}

bool CIcomRepeaterProtocolHandler::writeAMBE(CAMBEData& data)
{
	CDataQueue* dq = new CDataQueue(new CAMBEData(data));

	m_gwyQueue.addData(dq);

	return true;
}

bool CIcomRepeaterProtocolHandler::writeDD(CDDData& data)
{
	CDataQueue* dq = new CDataQueue(new CDDData(data));

	m_gwyQueue.addData(dq);

	return true;
}

bool CIcomRepeaterProtocolHandler::writeText(CTextData&)
{
	return true;
}

bool CIcomRepeaterProtocolHandler::writeStatus(CStatusData&)
{
	return true;
}

void CIcomRepeaterProtocolHandler::readIcomPackets()
{
	for (;;) {
		// No more data?
		CIPEndpoint sender;
		int length = m_socket.read(m_buffer, BUFFER_LENGTH, sender);
		if (length <= 0)
			return;

		if (sender != m_controller) {
			CLog::logError("Incoming Icom data from an unknown source");
			continue;
		}

		// Invalid packet type?
		if (length < 10 || m_buffer[0] != 'D' || m_buffer[1] != 'S' || m_buffer[2] != 'T' || m_buffer[3] != 'R') {
			CUtils::dump("Missing DSTR from the RP2C", m_buffer, length);
			continue;
		}

		// An ack
		if (length == 10 && m_buffer[6] == 0x72) {
			uint16_t seqNo = m_buffer[4] * 256U + m_buffer[5];

			if (seqNo == m_seqNo)
				m_seqNo++;
			else
				m_seqNo = seqNo;

			clearPendingPacket();
			continue;
		}

		// Check the fixed fields before reading flags or calling the frame decoders.
		if (m_buffer[6] == 0x73) {
			if (m_buffer[7] == 0x21 && length < 26)
				continue;
			if (m_buffer[7] == 0x11 && length < 60)
				continue;
			if (m_buffer[7] == 0x12 && (length < 29 || ((m_buffer[16] & 0x80) && length < 58)))
				continue;
		}

		// Send an ack for all packet types except an ack
		uint16_t seqNo = m_buffer[4] * 256U + m_buffer[5];
		sendAck(seqNo);

		// Heard data
		if (m_buffer[6] == 0x73 && m_buffer[7] == 0x21) {
			CHeardData* heard = new CHeardData;
			bool ret = heard->setIcomRepeaterData(m_buffer, length, sender);
			if (!ret) {
				CLog::logError("Invalid heard data from the RP2C");
				delete heard;
				continue;
			}

			m_rptrQueue.addData(new CDataQueue(heard));
			continue;
		}

		// Poll data
		if (m_buffer[6] == 0x73 && m_buffer[7] == 0x00) {
			m_rptrQueue.addData(new CDataQueue);
			continue;
		}

		// DD Data
		if (m_buffer[6] == 0x73 && m_buffer[7] == 0x11) {
			CDDData* data = new CDDData;
			bool ret = data->setIcomRepeaterData(m_buffer, length, sender);
			if (!ret) {
				CLog::logError("Invalid DD data from the RP2C");
				delete data;
				continue;
			}

			m_rptrQueue.addData(new CDataQueue(data));
			continue;
		}

		// DV data
		if (m_buffer[6] == 0x73 && m_buffer[7] == 0x12 && m_buffer[10] == 0x20) {
			if ((m_buffer[16] & 0x80) == 0x80) {
				CHeaderData* header = new CHeaderData;
				bool ret = header->setIcomRepeaterData(m_buffer, length, true, sender);
				if (!ret) {
					CLog::logError("Invalid header data or checksum from the RP2C");
					delete header;
					continue;
				}

				if (m_over1)
					sendMultiReply(*header);
				else
					sendSingleReply(*header);

				m_rptrQueue.addData(new CDataQueue(header));
				continue;
			} else {
				CAMBEData* data = new CAMBEData;
				bool ret = data->setIcomRepeaterData(m_buffer, length, sender);
				if (!ret) {
					CLog::logError("Invalid AMBE data from the RP2C");
					delete data;
					continue;
				}

				m_rptrQueue.addData(new CDataQueue(data));
				continue;
			}
		}

		// An unknown type
		CUtils::dump("Unknown packet type from the RP2C", m_buffer, length);
	}
}

void CIcomRepeaterProtocolHandler::sendGwyPackets()
{
	// Anything to send
	if (m_gwyQueue.empty() && m_ackQueue == NULL)
		return;

	if (m_tries > 0U && !m_retryTimer.hasExpired())
		return;

	if (m_ackQueue == NULL) {
		m_ackQueue = m_gwyQueue.getData();
		if (m_ackQueue == NULL) {
			CLog::logError("getData of a non-empty gateway queue is NULL");
			return;
		}
	}

	unsigned int length = 0U;

	switch (m_ackQueue->getType()) {
		case RT_HEADER: {
				CHeaderData* header = m_ackQueue->getHeader();
				header->setRptSeq(m_seqNo);
				length = header->getIcomRepeaterData(m_buffer, 60U, true);
			}
			break;

		case RT_AMBE: {
				CAMBEData* data = m_ackQueue->getAMBE();
				data->setRptSeq(m_seqNo);
				length = data->getIcomRepeaterData(m_buffer, 60U);
			}
			break;

		case RT_DD: {
				CDDData* data = m_ackQueue->getDD();
				data->setRptSeq(m_seqNo);
				length = data->getIcomRepeaterData(m_buffer, BUFFER_LENGTH);
			}
			break;

		default:
			break;
	}

	if (length > 0U) {
		m_socket.write(m_buffer, length, m_controller);

		m_tries++;
		m_retryTimer.start();

		if (m_tries > 0U && (m_tries % 100U) == 0U)
			CLog::logInfo("No reply from the RP2C after %u retries", m_tries);
	} else {
		// The RP2C never saw this packet. Reuse its sequence number for the next one.
		CLog::logError("Dropping Icom packet of type %u after serialization failed", static_cast<unsigned int>(m_ackQueue->getType()));
		clearPendingPacket();
	}
}

void CIcomRepeaterProtocolHandler::clearPendingPacket()
{
	free(m_ackQueue);
	m_ackQueue = NULL;
	m_retryTimer.stop();
	m_tries = 0U;
}

REPEATER_TYPE CIcomRepeaterProtocolHandler::read()
{
	if (m_rptrQueue.empty()) {
		m_type = RT_NONE;
	} else {
		CDataQueue* dq = m_rptrQueue.peek();
		if (dq == NULL) {
			CLog::logError("Peek of a non-empty repeater queue is NULL");
			m_type = RT_NONE;
		} else {
			m_type = dq->getType();
		}
	}

	return m_type;
}

CPollData* CIcomRepeaterProtocolHandler::readPoll()
{
	if (m_type != RT_POLL)
		return NULL;

	CDataQueue* dq = m_rptrQueue.getData();
	if (dq == NULL) {
		CLog::logError("Missing DataQueue in readPoll");
		return NULL;
	}

	if (dq->getType() != RT_POLL) {
		CLog::logError("Wrong DataQueue type in readPoll");
		delete dq;
		return NULL;
	}

	delete dq;

	return new CPollData("icom_rp2c", m_controller, m_socket.getPort());
}

CHeaderData* CIcomRepeaterProtocolHandler::readHeader()
{
	if (m_type != RT_HEADER)
		return NULL;

	CDataQueue* dq = m_rptrQueue.getData();
	if (dq == NULL) {
		CLog::logError("Missing DataQueue in readHeader");
		return NULL;
	}

	if (dq->getType() != RT_HEADER) {
		CLog::logError("Wrong DataQueue type in readHeader");
		delete dq;
		return NULL;
	}

	CHeaderData* header = dq->getHeader();

	delete dq;

	return header;
}

CAMBEData* CIcomRepeaterProtocolHandler::readAMBE()
{
	if (m_type != RT_AMBE)
		return NULL;

	CDataQueue* dq = m_rptrQueue.getData();
	if (dq == NULL) {
		CLog::logError("Missing DataQueue in readData");
		return NULL;
	}

	if (dq->getType() != RT_AMBE) {
		CLog::logError("Wrong DataQueue type in readData");
		delete dq;
		return NULL;
	}

	CAMBEData* data = dq->getAMBE();

	delete dq;

	return data;
}

CHeardData* CIcomRepeaterProtocolHandler::readHeard()
{
	if (m_type != RT_HEARD)
		return NULL;

	CDataQueue* dq = m_rptrQueue.getData();
	if (dq == NULL) {
		CLog::logError("Missing DataQueue in readHeard");
		return NULL;
	}

	if (dq->getType() != RT_HEARD) {
		CLog::logError("Wrong DataQueue type in readHeard");
		delete dq;
		return NULL;
	}

	CHeardData* heard = dq->getHeard();

	delete dq;

	return heard;
}

CDDData* CIcomRepeaterProtocolHandler::readDD()
{
	if (m_type != RT_DD)
		return NULL;

	CDataQueue* dq = m_rptrQueue.getData();
	if (dq == NULL) {
		CLog::logError("Missing DataQueue in readData");
		return NULL;
	}

	if (dq->getType() != RT_DD) {
		CLog::logError("Wrong DataQueue type in readData");
		delete dq;
		return NULL;
	}

	CDDData* data = dq->getDD();

	delete dq;

	return data;
}

CHeaderData* CIcomRepeaterProtocolHandler::readBusyHeader()
{
	return NULL;
}

CAMBEData* CIcomRepeaterProtocolHandler::readBusyAMBE()
{
	return NULL;
}

void CIcomRepeaterProtocolHandler::close()
{
	m_killed = true;
	CLog::logInfo("Stopping Icom Repeater protocol handler thread");
	Wait();
}

bool CIcomRepeaterProtocolHandler::sendAck(uint16_t seqNo)
{
	unsigned char buffer[10U];

	buffer[0U] = 'D';
	buffer[1U] = 'S';
	buffer[2U] = 'T';
	buffer[3U] = 'R';

	buffer[4U] = seqNo / 256U;
	buffer[5U] = seqNo % 256U;

	buffer[6U] = 0x72U;
	buffer[7U] = 0x00U;

	buffer[8U] = 0x00U;
	buffer[9U] = 0x00U;

	return m_socket.write(buffer, 10U, m_controller);
}

void CIcomRepeaterProtocolHandler::sendSingleReply(const CHeaderData& header)
{
	unsigned int id = ::rand() % 0xFFFF;

	CHeaderData replyHdr;
	replyHdr.setId(id);
	replyHdr.setBand1(0xFFU);
	replyHdr.setBand2(0xFFU);
	replyHdr.setBand3(0xFFU);
	replyHdr.setFlag1(0x01U);
	replyHdr.setMyCall1(header.getRptCall2());
	replyHdr.setMyCall2("    ");
	replyHdr.setYourCall(header.getMyCall1());
	replyHdr.setRptCall1(header.getRptCall2());
	replyHdr.setRptCall2(header.getRptCall1());

	writeHeader(replyHdr);

	unsigned char buffer[DV_FRAME_MAX_LENGTH_BYTES];
	::memcpy(buffer + 0U, NULL_AMBE_DATA_BYTES, VOICE_FRAME_LENGTH_BYTES);
	::memcpy(buffer + VOICE_FRAME_LENGTH_BYTES, END_PATTERN_BYTES, END_PATTERN_LENGTH_BYTES);

	CAMBEData replyData;
	replyData.setId(id);
	replyData.setBand1(0xFFU);
	replyData.setBand2(0xFFU);
	replyData.setBand3(0xFFU);
	replyData.setSeq(0x40U);		// Seq = 0 and end-of-data
	replyData.setData(buffer, DV_FRAME_MAX_LENGTH_BYTES);

	writeAMBE(replyData);
}

void CIcomRepeaterProtocolHandler::sendMultiReply(const CHeaderData& header)
{
	unsigned int id = ::rand() % 0xFFFF;

	CHeaderData replyHdr;
	replyHdr.setId(id);
	replyHdr.setBand1(0xFFU);
	replyHdr.setBand2(0xFFU);
	replyHdr.setBand3(0xFFU);
	replyHdr.setFlag1(0x41U);
	replyHdr.setMyCall1(header.getRptCall2());
	replyHdr.setMyCall2("    ");
	replyHdr.setYourCall(header.getMyCall1());
	replyHdr.setRptCall1(header.getRptCall2());
	replyHdr.setRptCall2(header.getRptCall1());

	writeHeader(replyHdr);

	CAMBEData replyData;
	unsigned char buffer[DV_FRAME_LENGTH_BYTES];

	replyData.setId(id);
	replyData.setBand1(0xFFU);
	replyData.setBand2(0xFFU);
	replyData.setBand3(0xFFU);

	::memcpy(buffer + 0U, NULL_AMBE_DATA_BYTES, VOICE_FRAME_LENGTH_BYTES);
	::memcpy(buffer + VOICE_FRAME_LENGTH_BYTES, END_PATTERN_BYTES + 0U, 3U);

	replyData.setSeq(0x00U);		// Seq = 0
	replyData.setData(buffer, DV_FRAME_LENGTH_BYTES);

	writeAMBE(replyData);

	::memset(buffer + 0U, 0x00, DV_FRAME_LENGTH_BYTES);
	::memcpy(buffer + 0U, END_PATTERN_BYTES + 3U, 3U);

	replyData.setSeq(0x41U);		// Seq = 1 and end-of-data
	replyData.setData(buffer, DV_FRAME_LENGTH_BYTES);

	writeAMBE(replyData);
}

void CIcomRepeaterProtocolHandler::free(CDataQueue* dataQueue)
{
	if (dataQueue == NULL)
		return;

	switch (dataQueue->getType()) {
		case RT_HEADER:
			delete dataQueue->getHeader();
			break;
		case RT_HEARD:
			delete dataQueue->getHeard();
			break;
		case RT_AMBE:
			delete dataQueue->getAMBE();
			break;
		case RT_DD:
			delete dataQueue->getDD();
			break;
		default:
			break;
	}

	delete dataQueue;
}
