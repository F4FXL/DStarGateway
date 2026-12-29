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

#include "DStarDefines.h"
#include "DTGEvents.h"
#include "DTGNetwork.h"
#include "DTGPacket.h"
#include "HeaderData.h"
#include "Timer.h"
#include "DTGProtocolHandlerPool.h"
#include "CallsignList.h"
#include "RepeaterCallback.h"
#include <future>
#include <memory>
#include <string>
#include <vector>


// One session per DV module, driven by the gateway thread.
class CDTGHandler {
public:
	~CDTGHandler();

	static CDTGHandler* add(const std::string& module, const TDTG& network, const TDTGInfo& info, IRepeaterCallback* destination);
	static void startup();
	static void clock(unsigned int ms);
	static void unlink();
	static void finalise();

	static void setDTGProtocolHandlerPool(CDTGProtocolHandlerPool* pool);

	static void setEvents(IDTGEvents* events);
	static void setWhiteList(const CCallsignList* list);
	static void setBlackList(const CCallsignList* list);
	static bool isGroupCall(const std::string& yourCall);
	bool writeHeader(const CHeaderData& header);
	bool writeAMBE(const CAMBEData& frame);
	void resetStream();
	void endVoice();

	void disconnect();
	void setWatchdog(const std::string& text);
	bool isLinked() const { return m_state == LINKED; }
	bool isDisconnecting() const { return m_state == DISCONNECTING; }

private:
	enum State { STOPPED, RESOLVING, CONNECTING, AUTHENTICATING, LINKED, RETRY, DISCONNECTING };

	CDTGHandler(const std::string& module, const TDTG& network, const TDTGInfo& info, IRepeaterCallback* destination);
	void start(DTGEvent event);
	void report(DTGEvent event);
	void clockInt(unsigned int ms);
	void resolve();
	void connect(const std::vector<CIPAddress>& addresses);
	void releaseProtocol();
	void retry();
	void stop();
	void process(const CDTGPacket& packet);
	void processVoice(const CDTGPacket& packet);
	void sendControl(DTG_PACKET_TYPE type);
	void sendInfo();

	static std::vector<std::unique_ptr<CDTGHandler>> m_sessions;
	static CDTGProtocolHandlerPool* m_pool;
	static IDTGEvents* m_events;
	static const CCallsignList* m_whiteList;
	static const CCallsignList* m_blackList;

	const std::string m_module;
	const TDTG m_network;
	const std::string m_logPrefix;
	TDTGInfo m_info;
	CHeaderData m_txHeader;
	IRepeaterCallback* const m_destination;
	unsigned int m_rxStream = 0U;
	CHeaderData m_rxHeader;
	unsigned int m_rxSeq = 0U;
	CTimer m_rxTimer{1000U, NETWORK_TIMEOUT};
	CDTGProtocolHandler* m_protocol;
	std::future<std::vector<CIPAddress>> m_lookup;
	bool m_relinking;
	State m_state = STOPPED;
	CTimer m_timer{1000U};
	CTimer m_poll{1000U, 5U};
	unsigned int m_delay = 1U;
	unsigned int m_disconnects = 0U;
};
