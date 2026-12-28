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

#pragma once

#include <array>
#include <string>

class CHeaderData;
class CAMBEData;

enum DTG_PACKET_TYPE : unsigned char {
	DTG_NONE       = 0x00U,
	DTG_CONNECT    = 0x01U,
	DTG_CHALLENGE  = 0x02U,
	DTG_AUTH       = 0x03U,
	DTG_ACK        = 0x04U,
	DTG_NAK        = 0x05U,
	DTG_POLL       = 0x06U,
	DTG_DISCONNECT = 0x07U,
	DTG_DISC_ACK   = 0x08U,
	DTG_INFO       = 0x09U,
	DTG_VOICE      = 0x10U,
	DTG_TEXT       = 0x20U
};

struct TDTGInfo {
	std::string type;
	std::string version;
	std::string watchdog;
	double frequency = 0.0;
	double offset = 0.0;
	double range = 0.0;
	double agl = 0.0;
	double latitude = 0.0;
	double longitude = 0.0;
	std::string description1;
	std::string description2;
	std::string url;
};

// One DTG v1 datagram. The module is the complete eight-byte repeater callsign.
class CDTGPacket {
public:
	bool setConnect(const std::string& module, const std::string& software);
	bool setAuth(const std::string& module, const std::array<unsigned char, 32U>& mac);
	bool setControl(const std::string& module, DTG_PACKET_TYPE type);
	bool setInfo(const std::string& module, const TDTGInfo& info);
	bool setVoice(const std::string& module, const CHeaderData& header, const CAMBEData& frame);

	// Only accept packets the server can send to this module.
	bool setData(const unsigned char* data, unsigned int length, const std::string& module);
	bool getChallenge(std::array<unsigned char, 16U>& nonce) const;
	bool getVoice(CHeaderData& header, CAMBEData& frame) const;
	std::string getText() const;
	unsigned char getReason() const;

	DTG_PACKET_TYPE getType() const { return m_length == 0U ? DTG_NONE : static_cast<DTG_PACKET_TYPE>(m_data[3U]); }
	const unsigned char* getData() const { return m_data.data(); }
	unsigned int getLength() const { return m_length; }

private:
	bool start(const std::string& module, DTG_PACKET_TYPE type, unsigned int length);
	void putField(unsigned int offset, unsigned int width, const std::string& text);
	void putNumber(unsigned int offset, unsigned int width, unsigned int precision, double value, bool sign);

	std::array<unsigned char, 244U> m_data{};
	unsigned int m_length = 0U;
};
