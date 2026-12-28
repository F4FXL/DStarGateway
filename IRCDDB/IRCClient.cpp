/*
CIRCDDB - ircDDB client library in C++

Copyright (C) 2010-2011   Michael Dirska, DL1BFF (dl1bff@mdx.de)
Copyright (C) 2012        Jonathan Naylor, G4KLX
Copyright (c) 2017 by Thomas A. Early

Copyright (c) 2021-2026 by Geoffrey Merck F4FXL / KC3FRA

This program is free software: you can redistribute it and/or modify
it under the terms of the GNU General Public License as published by
the Free Software Foundation, either version 2 of the License, or
(at your option) any later version.

This program is distributed in the hope that it will be useful,
but WITHOUT ANY WARRANTY; without even the implied warranty of
MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
GNU General Public License for more details.

You should have received a copy of the GNU General Public License
along with this program.  If not, see <http://www.gnu.org/licenses/>.
*/

#include "IRCClient.h"
#include "NetUtils.h"
#include "TCPReaderWriterClient.h"
#include "Utils.h"
#include "Log.h"

#include <algorithm>
#include <chrono>
#include <memory>

IRCClient::IRCClient(IRCApplication *app, const std::string& update_channel, const std::string& hostName,
                     unsigned int port, const std::string& callsign, const std::string& password,
                     const std::string& versionInfo, const std::string& address4, const std::string& address6,
                     unsigned char ipFlags) :
m_hostName(hostName),
m_address4(address4),
m_address6(address6),
m_ipFlags(ipFlags),
m_port(port),
m_app(app)
{
	if (m_app != nullptr)
		m_app->setLogHost(m_hostName);
	std::string nick = callsign;
	CUtils::ToLower(nick);
	m_proto = new IRCProtocol(app, nick, password, update_channel, versionInfo);
}

IRCClient::~IRCClient()
{
    stopWork();       
    delete m_proto;
}

void IRCClient::startWork()
{
    if (m_thread.joinable())
        return;

    m_terminateThread.store(false, std::memory_order_relaxed);
    m_thread = std::thread(&IRCClient::Entry, this);
}

void IRCClient::stopWork()
{
    m_terminateThread.store(true, std::memory_order_relaxed);
    if (m_thread.joinable())
        m_thread.join();
}

// Keep the protocol timers in half-second ticks, including during reconnects.
bool IRCClient::waitTicks(unsigned int ticks)
{
	for (unsigned int i = 0; i < ticks && !m_terminateThread; ++i)
		std::this_thread::sleep_for(std::chrono::milliseconds(500));
	return !m_terminateThread;
}

void IRCClient::Entry()
{
	const char* prefix = m_app != nullptr ? m_app->logPrefix() : "[ircDDB]";
	while (!m_terminateThread) {
		auto candidates = CIPAddress::resolve(m_hostName);
		auto address = CNetUtils::selectAddress(candidates, m_ipFlags);
		if (!address.isValid())
			CLog::logWarning("%s IRCClient: no usable address for %s", prefix, m_hostName.c_str());

		while (address.isValid() && !m_terminateThread) {
			// Try one endpoint at a time so stopWork can interrupt a list of retries.
			CTCPReaderWriterClient socket(address.toString(), m_port, m_address4, m_address6,
			                              (m_ipFlags & IPS_PREFER_IPV6) != 0U);
			if (socket.open(IPV6_SOURCE_PREFER_PUBLIC)) {
				CLog::logInfo("%s TCP connected to %s", prefix, address.toString().c_str());
				runSession(socket);
				CLog::logInfo("%s TCP disconnected", prefix);
				break;
			}
			CLog::logWarning("%s TCP connection to %s failed", prefix, address.toString().c_str());
			candidates.erase(std::find(candidates.begin(), candidates.end(), address));
			address = CNetUtils::selectAddress(candidates, m_ipFlags);
			if (address.isValid() && !waitTicks(2U))
				return;
		}
		if (!waitTicks(30U))
			return;
	}
}

void IRCClient::runSession(CTCPReaderWriterClient& socket)
{
	IRCMessageQueue recvQ, sendQ;
	IRCReceiver receiver(socket, &recvQ);
	receiver.startWork();
	m_proto->setNetworkReady(true);
	bool connected = true;
	while (connected && waitTicks(1U) && !recvQ.isEOF() && m_proto->processQueues(&recvQ, &sendQ)) {
		while (auto* message = sendQ.getMessage()) {
			std::unique_ptr<IRCMessage> owner(message);
			std::string out;
			message->composeMessage(out);
			// Preserve the original 200-byte buffer limit including the terminator.
			if (out.empty() || out.size() >= 200U || out.back() != '\n' || !socket.writeLine(out)) {
				CLog::logWarning("%s IRCClient: invalid line or TCP write failure", m_app != nullptr ? m_app->logPrefix() : "[ircDDB]");
				connected = false;
				break;
			}
		}
	}

	if (m_app) {
		m_app->setSendQ(nullptr);
		m_app->userListReset();
	}
	m_proto->setNetworkReady(false);
	receiver.stopWork();
	// Preserve the existing grace period before destroying the application queues.
	std::this_thread::sleep_for(std::chrono::seconds(2));
}
