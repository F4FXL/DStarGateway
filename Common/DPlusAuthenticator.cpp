/*
 *   Copyright (C) 2012,2013,2015 by Jonathan Naylor G4KLX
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
#include <algorithm>
#include <array>
#include <unordered_map>
#include <cstring>
#include <boost/algorithm/string.hpp>

#include "Thread.h"
#include "DPlusAuthenticator.h"
#include "UDPReaderWriter.h"
#include "DStarDefines.h"
#include "TCPReaderWriterClient.h"
#include "NetUtils.h"
#include "Defs.h"
#include "Log.h"

const std::string OPENDSTAR_HOSTNAME = "auth.dstargateway.org";
const unsigned int OPENDSTAR_PORT = 20001U;

const unsigned int TCP_TIMEOUT = 10U;

CDPlusAuthenticator::CDPlusAuthenticator(const std::string& loginCallsign, const std::string& gatewayCallsign, const std::string& address4, const std::string& address6, bool preferIPv6, CCacheManager* cache) :
CThread("DPlus"),
m_loginCallsign(loginCallsign),
m_address4(address4),
m_address6(address6),
m_preferIPv6(preferIPv6),
m_cache(cache),
m_timer(1U, 6U * 3600U),		// 6 hours
m_killed(false)
{
	assert(cache != nullptr);
	boost::trim(m_loginCallsign);
	if (m_loginCallsign.empty()) {
		m_loginCallsign = gatewayCallsign.substr(0U, LONG_CALLSIGN_LENGTH - 1U);
		boost::trim(m_loginCallsign);
	}
	assert(!m_loginCallsign.empty());
	m_loginCallsign.resize(LONG_CALLSIGN_LENGTH, ' ');
}

CDPlusAuthenticator::~CDPlusAuthenticator()
{
}

void CDPlusAuthenticator::start()
{
	Create();
	Run();
}

void* CDPlusAuthenticator::Entry()
{
	CLog::logInfo("Starting the D-Plus Authenticator thread");

	authenticate(OPENDSTAR_HOSTNAME, OPENDSTAR_PORT);

	m_timer.start();

#ifndef DEBUG_DSTARGW
	try {
#endif
		while (!m_killed) {
			if (m_timer.hasExpired()) {
				authenticate(OPENDSTAR_HOSTNAME, OPENDSTAR_PORT);
				m_timer.start();
			}

			Sleep(1000UL);

			m_timer.clock();
		}
#ifndef DEBUG_DSTARGW
	}
	catch (std::exception& e) {
		std::string message(e.what());
		CLog::logError("Exception raised in the D-Plus Authenticator thread - \"%s\"", message.c_str());
		throw;
	}
	catch (...) {
		CLog::logError("Unknown exception raised in the D-Plus Authenticator thread");
		throw;
	}
#endif

	CLog::logInfo("Stopping the D-Plus Authenticator thread");

	return NULL;
}

void CDPlusAuthenticator::stop()
{
	m_killed = true;
	CLog::logInfo("Stopping D-Plus Authenticator");
	Wait();
}

namespace {
using Request = std::array<unsigned char, 56U>;

Request makeRequest(const std::string& login, unsigned char id, bool poll)
{
	Request request;
	request.fill(' ');
	request[0] = 0x38U;
	request[1] = poll ? 0x20U : 0xC0U;
	request[2] = 0x01U;
	request[3] = poll ? 0x01U : 0x00U;
	std::memcpy(request.data() + 4U, login.data(), LONG_CALLSIGN_LENGTH);
	std::memcpy(request.data() + 12U, "DV019999", 8U);
	if (poll)
		std::memcpy(request.data() + 20U, login.data(), LONG_CALLSIGN_LENGTH);
	std::memcpy(request.data() + 28U, "W7IB", 4U);
	request[32] = id;
	std::memcpy(request.data() + 40U, "DHS0257", 7U);
	return request;
}

enum class ReadResult { Complete, End, Error };

ReadResult readExact(CTCPReaderWriterClient& socket, unsigned char* buffer, unsigned int length)
{
	unsigned int offset = 0U;
	while (offset < length) {
		const int count = socket.read(buffer + offset, length - offset, TCP_TIMEOUT);
		if (count == -2 && offset == 0U)
			return ReadResult::End;
		if (count <= 0)
			return ReadResult::Error;
		offset += count;
	}
	return ReadResult::Complete;
}

std::string readField(const unsigned char* data, unsigned int width)
{
	const auto end = std::find(data, data + width, 0U);
	std::string value(data, end);
	boost::trim(value);
	return value;
}
}

bool CDPlusAuthenticator::authenticate(const std::string& hostname, unsigned int port)
{
	CTCPReaderWriterClient socket(hostname, port, m_address4, m_address6, m_preferIPv6);
	if (!socket.open())
		return false;

	const auto request = makeRequest(m_loginCallsign, '2', false);
	if (!socket.write(request.data(), request.size()))
		return false;

	// The directory uses an 8-byte header and 26-byte entries on either transport family.
	std::array<unsigned char, 4096U> buffer;
	std::unordered_map<std::string, std::vector<CIPAddress>> directory;
	bool received = false;
	while (!m_killed) {
		const auto result = readExact(socket, buffer.data(), 2U);
		if (result == ReadResult::End && received)
			break;
		if (result != ReadResult::Complete) {
			CLog::logWarning("D-Plus directory read failed for %s", hostname.c_str());
			return false;
		}

		const unsigned int length = (buffer[1] & 0x0FU) * 256U + buffer[0];
		if ((buffer[1] & 0xC0U) != 0xC0U || length < 8U || (length - 8U) % 26U != 0U ||
		    readExact(socket, buffer.data() + 2U, length - 2U) != ReadResult::Complete || buffer[2] != 0x01U) {
			CLog::logWarning("Invalid or incomplete D-Plus directory packet from %s", hostname.c_str());
			return false;
		}
		received = true;
		for (unsigned int i = 8U; i < length; i += 26U) {
			if ((buffer[i + 25U] & 0x80U) == 0U)
				continue;

			auto name = readField(buffer.data() + i + 16U, LONG_CALLSIGN_LENGTH);
			CLog::logDebug("D-Plus directory entry: %s", name.c_str());
			if (name.empty() || name.compare(0, 3, "XRF") == 0) //20261229 this test is historical, not sure what it was meant for. Has been here since https://github.com/g4klx/ircDDBGateway/blob/12d55cef370348ac867d03518f1631b414be15c5/Common/DPlusAuthenticator.cpp#L193
				continue;

			// This is a fixed-width text field, never a binary IPv6 address.
			const CIPAddress address(readField(buffer.data() + i, 16U));
			if (!CNetUtils::isUsableDestination(address))
				continue;

			name.resize(LONG_CALLSIGN_LENGTH - 1U, ' ');
			name += 'G';
			auto& addresses = directory[name];
			if (std::find(addresses.begin(), addresses.end(), address) == addresses.end())
				addresses.push_back(address);
		}
	}

	if (m_killed)
		return false;

	// A complete directory can still omit one family for a given gateway.
	for (const auto& entry : directory)
		m_cache->updateGateway(entry.first, CIPAddresses(entry.second), DP_DPLUS, false, true);

	CLog::logInfo("Registered with %s using callsign %s, received %zu D-Plus hosts",
	              hostname.c_str(), m_loginCallsign.c_str(), directory.size());
	return true;
}

bool CDPlusAuthenticator::poll(const std::string& hostname, unsigned int port, unsigned char id)
{
	if (port == 0U || port > UINT16_MAX)
		return false;

	CUDPReaderWriter socket(m_address4, m_address6, 0U);
	if (!socket.openWithIPv4Fallback())
		return false;

	const auto flags = m_preferIPv6 ? IPS_DUAL_PREFER_IPV6 : IPS_DUAL_PREFER_IPV4;
	const auto address = socket.selectAddress(CIPAddress::resolve(hostname), flags);
	if (!address.isValid())
		return false;

	const auto request = makeRequest(m_loginCallsign, id, true);
	return socket.write(request.data(), request.size(), CIPEndpoint(address, port));
}
