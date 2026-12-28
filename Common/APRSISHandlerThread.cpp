/*
 *   Copyright (c) 2021-2026 by Geoffrey Merck F4FXL / KC3FRA
 *   Copyright (C) 2010-2014,2018,2020 by Jonathan Naylor G4KLX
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
#include <sstream>
#include <iostream>
#include <boost/algorithm/string.hpp>

#include "APRSISHandlerThread.h"
#include "DStarDefines.h"
#include "Utils.h"
#include "Defs.h"
#include "Log.h"
#include "VersionInfo.h"
#include "APRSFormater.h"
#include "APRSParser.h"

// #define	DUMP_TX

const unsigned int APRS_TIMEOUT = 10U;
const unsigned int APRS_READ_TIMEOUT = 1U;
const unsigned int APRS_KEEP_ALIVE_TIMEOUT = 60U;

CAPRSISHandlerThread::CAPRSISHandlerThread(const std::string& callsign, const std::string& password, const std::string& address, const std::string& hostname, unsigned int port) :
CAPRSISHandlerThread(callsign, password, address, hostname, port, "")
{
}

CAPRSISHandlerThread::CAPRSISHandlerThread(const std::string& callsign, const std::string& password, const std::string& address, const std::string& hostname, unsigned int port, const std::string& filter) :
CAPRSISHandlerThread(callsign, password, address.empty() ? "0.0.0.0" : address, "", false, hostname, port, filter)
{
}

CAPRSISHandlerThread::CAPRSISHandlerThread(const std::string& callsign, const std::string& password,
                                         const std::string& address4, const std::string& address6, bool preferIPv6,
                                         const std::string& hostname, unsigned int port, const std::string& filter) :
CThread("APRS"),
m_username(callsign),
m_password(password),
m_ssid(callsign),
m_socket(hostname, port, address4, address6, preferIPv6),
m_queue(20U),
m_exit(false),
m_connected(false),
m_reconnectTimer(1000U),
m_keepAliveTimer(1000U, APRS_KEEP_ALIVE_TIMEOUT),
m_tries(0U),
m_APRSReadCallbacks(),
m_filter(filter),
m_clientName(CVersionInfo::getFullProductName())
{
	assert(!callsign.empty());
	assert(!password.empty());
	assert(!hostname.empty());
	assert(port > 0U);

	m_username.resize(LONG_CALLSIGN_LENGTH - 1U, ' ');
	boost::trim(m_username);
	boost::to_upper(m_username);

	m_ssid = callsign.size() >= LONG_CALLSIGN_LENGTH ? callsign.substr(LONG_CALLSIGN_LENGTH - 1U, 1) : "G";
}

CAPRSISHandlerThread::~CAPRSISHandlerThread() = default;

bool CAPRSISHandlerThread::start()
{
	Create();
	Run();

	return true;
}

void* CAPRSISHandlerThread::Entry()
{
	CLog::logInfo("Starting the APRS Writer thread");

	m_connected = connect();
	if (!m_connected) {
		CLog::logInfo("Connect attempt to the APRS server has failed");
		startReconnectionTimer();
	}

#ifndef DEBUG_DSTARGW
	try {
#endif
		m_keepAliveTimer.start();
		while (!m_exit) {
			// Only the APRS thread manipulates the timers.
			const auto elapsed = m_elapsed.exchange(0U);
			m_reconnectTimer.clock(elapsed);
			m_keepAliveTimer.clock(elapsed);
			if (!m_connected) {
				Sleep(100U);
				if (m_reconnectTimer.isRunning() && m_reconnectTimer.hasExpired()) {
					m_reconnectTimer.stop();

					CLog::logDebug("Trying to reconnect to the APRS server");
					m_connected = connect();
					if (!m_connected) {
						CLog::logInfo("Reconnect attempt to the APRS server has failed");
						startReconnectionTimer();
					}
					else {
						m_keepAliveTimer.start();
					}
				}
			}

			if (m_connected) {
				m_tries = 0U;

				if(!m_queue.empty()){
					auto frameStr = m_queue.getData();

					bool ret = m_socket.writeLine(frameStr);
					if (!ret) {
						m_connected = false;
						m_socket.close();
						CLog::logInfo("Error when writing to the APRS server");
						startReconnectionTimer();
						continue;
					}
					CLog::logInfo("APRS Frame sent to IS ==> %s", frameStr.c_str());
				}
				{
					std::string line;
					int length = m_socket.readLine(line, APRS_READ_TIMEOUT);

					if (length < 0 || m_keepAliveTimer.hasExpired()) {
						m_connected = false;
						m_socket.close();
						CLog::logError("Error when reading from the APRS server");
						startReconnectionTimer();
					}
					else if(length > 0 && line[0] == '#') {
						m_keepAliveTimer.start();
					}
					else if(line.length() > 0 && line[0] != '#') {
						m_keepAliveTimer.start();
						CLog::logDebug("APRS Frame received from IS <== %s", line.c_str());
						CAPRSFrame readFrame;
						if(CAPRSParser::parseFrame(line, readFrame)) {
							std::vector<IReadAPRSFrameCallback*> callbacks;
							{
								std::lock_guard<std::mutex> lock(m_callbackMutex);
								callbacks = m_APRSReadCallbacks;
							}
							for(auto cb : callbacks) {
								CAPRSFrame f(readFrame);
								cb->readAPRSFrame(f);
							}
						}
					}
				}
			}
		}

		m_connected = false;
		m_socket.close();

		while (!m_queue.empty()) {
			auto s = m_queue.getData();
			s.clear();
		}
#ifndef DEBUG_DSTARGW
	}
	catch (std::exception& e) {
		std::string message(e.what());
		CLog::logInfo("Exception raised in the APRS Writer thread - \"%s\"", message.c_str());
		throw;
	}
	catch (...) {
		CLog::logInfo("Unknown exception raised in the APRS Writer thread");
		throw;
	}
#endif

	CLog::logInfo("Stopping the APRS Writer thread");

	return NULL;
}

void CAPRSISHandlerThread::addReadAPRSCallback(IReadAPRSFrameCallback * cb)
{
	assert(cb != nullptr);
	std::lock_guard<std::mutex> lock(m_callbackMutex);
	m_APRSReadCallbacks.push_back(cb);
}

void CAPRSISHandlerThread::write(CAPRSFrame& frame)
{
	if (!m_connected)
		return;

	std::string frameString;
	if(CAPRSFormater::frameToString(frameString, frame)) {
		boost::trim_if(frameString, [] (char c) { return c == '\r' || c == '\n'; }); // trim all CRLF, we will add our own, just to make sure we get rid of any garbage that might come from slow data
		CLog::logTrace("Queued APRS Frame : %s", frameString.c_str());
		frameString.append("\r\n");

		m_queue.addData(frameString);
	}
}

bool CAPRSISHandlerThread::isConnected() const
{
	return m_connected;
}

void CAPRSISHandlerThread::stop()
{
	m_exit = true;

	Wait();
}

void CAPRSISHandlerThread::clock(unsigned int ms)
{
	m_elapsed.fetch_add(ms);
}

bool CAPRSISHandlerThread::connect()
{
	m_socket.close();
	bool ret = m_socket.open();
	if (!ret)
		return false;

	// Wait for the server banner.
	int length;
	std::string serverResponse("");
	length = m_socket.readLine(serverResponse, APRS_TIMEOUT);
	if (length < 0) {
		CLog::logInfo("Connection lost while waiting for the APRS server banner");
		m_socket.close();
		return false;
	}
	if (length == 0) {
		CLog::logInfo("No reply from the APRS server after %u seconds", APRS_TIMEOUT);
		m_socket.close();
		return false;
	}
	CLog::logInfo("Received login banner : %s", serverResponse.c_str());

	std::string filter(m_filter);
	if (filter.length() > 0) filter = " filter " + filter;
	std::stringstream connectString;
	connectString 	<< "User " << m_username << "-" << m_ssid
					<< " pass " << m_password
					<< " vers " << (!m_clientName.empty() ? m_clientName : CVersionInfo::getFullProductName())
					<< filter << "\r\n";
	ret = m_socket.writeLine(connectString.str());
	if (!ret) {
		m_socket.close();
		return false;
	}
	
	length = m_socket.readLine(serverResponse, APRS_TIMEOUT);
	if (length == 0) {
		CLog::logInfo("No reply from the APRS server after %u seconds", APRS_TIMEOUT);
		m_socket.close();
		return false;
	}
	if (length < 0) {
		CLog::logInfo("Error when reading from the APRS server (connect)");
		m_socket.close();
		return false;
	}

	CLog::logInfo("Response from APRS server: %s", serverResponse.c_str());

	CLog::logInfo("Connected to the APRS server");

	return true;
}

void CAPRSISHandlerThread::startReconnectionTimer()
{
	// Clamp at a ten minutes reconnect time
	m_tries++;
	if (m_tries > 10U)
		m_tries = 10U;

	CLog::logDebug("Next APRS reconnection try in %u minute", m_tries);

	m_reconnectTimer.setTimeout(m_tries * 60U);
	m_reconnectTimer.start();
}
