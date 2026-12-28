/*
CIRCDDB - ircDDB client library in C++

Copyright (C) 2010-2011   Michael Dirska, DL1BFF (dl1bff@mdx.de)
Copyright (C) 2011,2012   Jonathan Naylor, G4KLX
Copyright (c) 2017 by Thomas A. Early N7TAE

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

#pragma once

#include <string>
#include <thread>
#include <atomic>   

#include "IPSelection.h"
#include "IRCReceiver.h"
#include "IRCMessageQueue.h"
#include "IRCProtocol.h"
#include "IRCApplication.h"

class CTCPReaderWriterClient;

class IRCClient
{
public:
	IRCClient(IRCApplication *app, const std::string& update_channel, const std::string& hostName,
	          unsigned int port, const std::string& callsign, const std::string& password,
	          const std::string& versionInfo, const std::string& address4, const std::string& address6,
	          unsigned char ipFlags);
	~IRCClient();
	void startWork();
	void stopWork();

protected:
	void Entry();

private:
	bool waitTicks(unsigned int ticks);
	void runSession(CTCPReaderWriterClient& socket);

	std::string m_hostName;
	std::string m_address4;
	std::string m_address6;
	const unsigned char m_ipFlags;
	unsigned int m_port;
	std::atomic<bool> m_terminateThread{false};

	IRCProtocol *m_proto;
	IRCApplication *m_app;
	std::thread m_thread;

};
