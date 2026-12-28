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

#include "DTGNetwork.h"
#include "DTGPacket.h"
#include "HeaderData.h"
#include "Timer.h"
#include "UDPReaderWriter.h"
#include <future>
#include <string>
#include <vector>

// One session per DV module, driven by the gateway thread.
class CDTGHandler {
public:
	CDTGHandler(const std::string& module, const TDTG& network, const TDTGInfo& info,
	            const std::string& address4, const std::string& address6, IP_SELECTION selection);

	static bool isGroupCall(const std::string& yourCall);
	bool writeHeader(const CHeaderData& header);
	bool writeAMBE(const CAMBEData& frame);
	void resetStream();

	void start();
	void clock(unsigned int ms);
	void disconnect();
	void setWatchdog(const std::string& text);
	bool isLinked() const { return m_state == LINKED; }
	bool isDisconnecting() const { return m_state == DISCONNECTING; }

private:
	enum State { STOPPED, RESOLVING, CONNECTING, AUTHENTICATING, LINKED, RETRY, DISCONNECTING };

	void resolve();
	void connect(const std::vector<CIPAddress>& addresses);
	void retry();
	void stop();
	void process(const CDTGPacket& packet);
	void sendControl(DTG_PACKET_TYPE type);
	void sendInfo();

	const std::string m_module;
	const TDTG m_network;
	TDTGInfo m_info;
	CHeaderData m_txHeader;
	CUDPReaderWriter m_socket;
	const IP_SELECTION m_selection;
	CIPEndpoint m_server;
	std::future<std::vector<CIPAddress>> m_lookup;
	State m_state = STOPPED;
	CTimer m_timer{1000U};
	CTimer m_poll{1000U, 5U};
	unsigned int m_delay = 1U;
	unsigned int m_disconnects = 0U;
};
