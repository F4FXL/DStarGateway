/*
 *   Copyright (c) 2026 by Geoffrey Merck F4FXL / KC3FRA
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

#include "DTGPacket.h"
#include "AMBEData.h"
#include "HeaderData.h"
#include "DStarDefines.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <iomanip>
#include <locale>
#include <sstream>

namespace {
constexpr unsigned int HEADER_LENGTH = 12U;
constexpr unsigned int VOICE_LENGTH = 15U + RADIO_HEADER_LENGTH_BYTES + DV_FRAME_LENGTH_BYTES;

bool validModule(const std::string& module)
{
	return module.size() == LONG_CALLSIGN_LENGTH && module.back() >= 'A' && module.back() <= 'D' &&
	       module.front() != ' ' && module.find_first_not_of(" ABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789") == std::string::npos;
}
}

bool CDTGPacket::start(const std::string& module, DTG_PACKET_TYPE type, unsigned int length)
{
	m_length = 0U;
	if (!validModule(module))
		return false;

	::memcpy(m_data.data(), "DTG", 3U);
	m_data[3U] = type;
	::memcpy(m_data.data() + 4U, module.data(), LONG_CALLSIGN_LENGTH);
	m_length = length;
	return true;
}

void CDTGPacket::putField(unsigned int offset, unsigned int width, const std::string& text)
{
	for (unsigned int i = 0U; i < width; ++i) {
		const unsigned char c = i < text.size() ? text[i] : ' ';
		m_data[offset + i] = c >= 0x20U && c <= 0x7EU ? c : ' ';
	}
}

void CDTGPacket::putNumber(unsigned int offset, unsigned int width, unsigned int precision, double value, bool sign)
{
	std::ostringstream field;
	field.imbue(std::locale::classic());
	if (sign)
		field << std::showpos;
	field << std::fixed << std::internal << std::setfill('0') << std::setw(width) << std::setprecision(precision) << value;
	// Never truncate a number into a different station coordinate or frequency.
	const std::string text = field.str();
	putField(offset, width, std::isfinite(value) && text.size() == width ? text : "");
}

bool CDTGPacket::setConnect(const std::string& module, const std::string& software)
{
	if (!start(module, DTG_CONNECT, 29U))
		return false;

	m_data[12U] = 1U;
	putField(13U, 16U, software);
	return true;
}

bool CDTGPacket::setAuth(const std::string& module, const std::array<unsigned char, 32U>& mac)
{
	if (!start(module, DTG_AUTH, 44U))
		return false;

	std::copy(mac.begin(), mac.end(), m_data.begin() + HEADER_LENGTH);
	return true;
}

bool CDTGPacket::setControl(const std::string& module, DTG_PACKET_TYPE type)
{
	if (type != DTG_POLL && type != DTG_DISCONNECT && type != DTG_DISC_ACK) {
		m_length = 0U;
		return false;
	}
	return start(module, type, HEADER_LENGTH);
}

bool CDTGPacket::setInfo(const std::string& module, const TDTGInfo& info)
{
	if (!start(module, DTG_INFO, m_data.size()))
		return false;

	putField(12U, 12U, info.type);
	putField(24U, 32U, info.version);
	putField(56U, 32U, info.watchdog);
	putNumber(88U, 11U, 5U, info.frequency, false);
	putNumber(99U, 10U, 5U, info.offset, true);
	putNumber(109U, 6U, 2U, info.range, false);
	putNumber(115U, 6U, 1U, info.agl, false);
	putNumber(121U, 9U, 5U, info.latitude, true);
	putNumber(130U, 10U, 5U, info.longitude, true);
	putField(140U, 20U, info.description1);
	putField(160U, 20U, info.description2);
	putField(180U, 64U, info.url);
	return true;
}

bool CDTGPacket::setVoice(const std::string& module, const CHeaderData& header, const CAMBEData& frame)
{
	if (!start(module, DTG_VOICE, VOICE_LENGTH))
		return false;

	if (frame.getSeq() > 20U || frame.getId() == 0U || frame.getId() != header.getId()) {
		m_length = 0U;
		return false;
	}

	// The reference gateway reserves zero for an idle stream.
	const unsigned int id = frame.getId() & 0xFFFFU;
	m_data[12U] = id >> 8;
	m_data[13U] = id == 0U ? 1U : id & 0xFFU;
	m_data[14U] = frame.getSeq() | (frame.isEnd() ? 0x40U : 0U);
	header.getData(m_data.data() + 15U, RADIO_HEADER_LENGTH_BYTES, true);
	frame.getData(m_data.data() + 56U, DV_FRAME_LENGTH_BYTES);
	return true;
}

bool CDTGPacket::setData(const unsigned char* data, unsigned int length, const std::string& module)
{
	m_length = 0U;
	if (data == nullptr || length < HEADER_LENGTH || !validModule(module) ||
	    ::memcmp(data, "DTG", 3U) != 0 || ::memcmp(data + 4U, module.data(), LONG_CALLSIGN_LENGTH) != 0)
		return false;

	switch (data[3U]) {
	case DTG_POLL:
	case DTG_DISCONNECT:
	case DTG_DISC_ACK:
	case DTG_ACK:
		if (length != HEADER_LENGTH)
			return false;
		break;
	case DTG_NAK:
		if (length != 13U)
			return false;
		break;
	case DTG_CHALLENGE:
		if (length != 28U)
			return false;
		break;
	case DTG_TEXT:
		if (length != 32U)
			return false;
		break;
	case DTG_VOICE:
		// Only the end bit may accompany a sequence number from 0 to 20.
		if (length != VOICE_LENGTH || (data[12U] == 0U && data[13U] == 0U) || (data[14U] & 0xBFU) > 20U)
			return false;
		break;
	default:
		return false;
	}

	::memmove(m_data.data(), data, length);
	m_length = length;
	return true;
}

bool CDTGPacket::getChallenge(std::array<unsigned char, 16U>& nonce) const
{
	if (getType() != DTG_CHALLENGE)
		return false;

	std::copy_n(m_data.begin() + HEADER_LENGTH, nonce.size(), nonce.begin());
	return true;
}

unsigned char CDTGPacket::getReason() const
{
	return getType() == DTG_NAK ? m_data[12U] : 0U;
}

std::string CDTGPacket::getText() const
{
	if (getType() != DTG_TEXT)
		return "";

	std::string text(m_data.begin() + HEADER_LENGTH, m_data.begin() + m_length);
	for (char& c : text) {
		if (c < ' ' || c > '~')
			c = ' ';
	}
	return text;
}

bool CDTGPacket::getVoice(CHeaderData& header, CAMBEData& frame) const
{
	if (getType() != DTG_VOICE)
		return false;

	const unsigned int id = (m_data[12U] << 8) | m_data[13U];
	// DTG v1 allows receivers to ignore the radio CRC, as the reference client does.
	header.setData(m_data.data() + 15U, RADIO_HEADER_LENGTH_BYTES, false);
	header.setId(id);
	frame.setId(id);
	frame.setSeq(m_data[14U] & 0x1FU);
	frame.setEnd((m_data[14U] & 0x40U) != 0U);
	frame.setData(m_data.data() + 56U, DV_FRAME_LENGTH_BYTES);
	return true;
}
