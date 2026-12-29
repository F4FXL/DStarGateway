/*
 *   Copyright (C) 2010,2012,2013 by Jonathan Naylor G4KLX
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

#include <cassert>
#include <cstring>

#include "PollData.h"
#include "DStarDefines.h"
#include "Utils.h"

CPollData::CPollData(const std::string& data1, const std::string& data2, DIRECTION direction, const CIPEndpoint& destination, unsigned int myPort) :
m_data1(data1),
m_data2(data2),
m_direction(direction),
m_dongle(false),
m_length(0U),
m_destination(destination),
m_myPort(myPort)
{
	assert(destination.getPort() > 0U);
}

CPollData::CPollData(const std::string& data, const CIPEndpoint& destination, unsigned int myPort) :
m_data1(data),
m_data2(),
m_direction(DIR_OUTGOING),
m_dongle(false),
m_length(0U),
m_destination(destination),
m_myPort(myPort)
{
	assert(destination.getPort() > 0U);
}

CPollData::CPollData(const CIPEndpoint& destination, unsigned int myPort) :
m_data1(),
m_data2(),
m_direction(DIR_OUTGOING),
m_dongle(false),
m_length(0U),
m_destination(destination),
m_myPort(myPort)
{
	assert(destination.getPort() > 0U);
}

CPollData::CPollData() :
m_data1(),
m_data2(),
m_direction(DIR_OUTGOING),
m_dongle(false),
m_length(0U),
m_destination(),
m_myPort(0U)
{
}

CPollData::~CPollData()
{
}

bool CPollData::setDExtraData(const unsigned char* data, unsigned int length, const CIPEndpoint& sender, unsigned int myPort)
{
	if (data == nullptr || sender.getPort() == 0U || length != 9U)
		return false;

	const char* text = reinterpret_cast<const char*>(data);
	m_data1.assign(text, ::strnlen(text, LONG_CALLSIGN_LENGTH));
	m_data1.resize(LONG_CALLSIGN_LENGTH, ' ');
	m_dongle  = data[LONG_CALLSIGN_LENGTH] != 0x00;

	m_length      = length;
	m_destination = sender;
	m_myPort      = myPort;

	return true;
}

bool CPollData::setDCSData(const unsigned char* data, unsigned int length, const CIPEndpoint& sender, unsigned int myPort)
{
	if (data == nullptr || sender.getPort() == 0U)
		return false;

	if (length != 17U && length != 22U)
		return false;

	// Byte 8 can be NUL between the two fixed-width callsigns.
	const std::string sdata(reinterpret_cast<const char*>(data), length);

	switch (length) {
		case 17U:
			m_data1       = sdata.substr(0, LONG_CALLSIGN_LENGTH);
			m_data2       = sdata.substr(9, LONG_CALLSIGN_LENGTH);
			m_direction   = DIR_INCOMING;
			break;

		case 22U:
			m_data1       = sdata.substr(0, LONG_CALLSIGN_LENGTH);
			m_data2       = sdata.substr(9, LONG_CALLSIGN_LENGTH - 1U);
			m_data2.push_back(sdata[17]);
			m_direction   = DIR_OUTGOING;
			break;
	}
	m_length      = length;
	m_destination = sender;
	m_myPort      = myPort;
	return true;
}

bool CPollData::setCCSData(const unsigned char* data, unsigned int length, const CIPEndpoint& sender, unsigned int myPort)
{
	if (data == nullptr || sender.getPort() == 0U || length != 25U)
		return false;

	const char* text = reinterpret_cast<const char*>(data);
	m_data1.assign(text, ::strnlen(text, 25U));
	m_data1.resize(25);
	m_length      = length;
	m_destination = sender;
	m_myPort      = myPort;

	return true;
}

bool CPollData::setDPlusData(const unsigned char* data, unsigned int length, const CIPEndpoint& sender, unsigned int myPort)
{
	if (data == nullptr || sender.getPort() == 0U || length != 3U)
		return false;

	m_length      = length;
	m_destination = sender;
	m_myPort      = myPort;

	return true;
}

unsigned int CPollData::getDExtraData(unsigned char *data, unsigned int length) const
{
	if (data == nullptr || length < 9U)
		return 0U;

	::memset(data, ' ', LONG_CALLSIGN_LENGTH);

	for (unsigned int i = 0U; i < m_data1.size() && i < LONG_CALLSIGN_LENGTH; i++)
		data[i] = m_data1.at(i);

	data[LONG_CALLSIGN_LENGTH] = 0x00;

	return 9U;
}

unsigned int CPollData::getDCSData(unsigned char *data, unsigned int length) const
{
	const unsigned int size = m_direction == DIR_OUTGOING ? 17U : 22U;
	if (data == nullptr || length < size)
		return 0U;

	if (m_direction == DIR_OUTGOING) {
		::memset(data, ' ', 17U);

		for (unsigned int i = 0U; i < m_data1.size() && i < LONG_CALLSIGN_LENGTH; i++)
			data[i + 0U] = m_data1.at(i);

		data[8U] = 0x00U;

		for (unsigned int i = 0U; i < m_data2.size() && i < LONG_CALLSIGN_LENGTH; i++)
			data[i + 9U] = m_data2.at(i);

		return 17U;
	} else {
		::memset(data, ' ', 22U);

		for (unsigned int i = 0U; i < m_data1.size() && i < LONG_CALLSIGN_LENGTH; i++)
			data[i + 0U] = m_data1.at(i);

		for (unsigned int i = 0U; i < m_data2.size() && i < (LONG_CALLSIGN_LENGTH - 1U); i++)
			data[i + 9U] = m_data2.at(i);

		if (m_data2.size() >= LONG_CALLSIGN_LENGTH)
			data[17U] = m_data2.at(LONG_CALLSIGN_LENGTH - 1U);

		data[18U] = 0x0AU;
		data[19U] = 0x00U;

		return 22U;
	}
}

unsigned int CPollData::getCCSData(unsigned char *data, unsigned int length) const
{
	if (data == nullptr || length < 25U)
		return 0U;

	::memset(data, ' ', 25U);

	for (unsigned int i = 0U; i < m_data1.size() && i < LONG_CALLSIGN_LENGTH; i++)
		data[i + 0U] = m_data1.at(i);

	if (m_data2.size()) {
		for (unsigned int i = 0U; i < m_data2.size() && i < LONG_CALLSIGN_LENGTH; i++)
			data[i + 8U] = m_data2.at(i);
	}

	return 25U;
}

unsigned int CPollData::getDPlusData(unsigned char *data, unsigned int length) const
{
	if (data == nullptr || length < 3U)
		return 0U;

	data[0U] = 0x03;
	data[1U] = 0x60;
	data[2U] = 0x00;

	return 3U;
}

std::string CPollData::getData1() const
{
	return m_data1;
}

void CPollData::setData1(const std::string& data)
{
	m_data1 = data;
}

std::string CPollData::getData2() const
{
	return m_data2;
}

void CPollData::setData2(const std::string& data)
{
	m_data2 = data;
}

bool CPollData::isDongle() const
{
	return m_dongle;
}

unsigned int CPollData::getYourPort() const
{
	return m_destination.getPort();
}

unsigned int CPollData::getMyPort() const
{
	return m_myPort;
}

DIRECTION CPollData::getDirection() const
{
	return m_direction;
}

unsigned int CPollData::getLength() const
{
	return m_length;
}
