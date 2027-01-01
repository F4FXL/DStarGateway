/*
 *   Copyright (C) 2010,2011 by Jonathan Naylor G4KLX
 *   Copyright (c) 2017,2018 by Thomas A. Early N7TAE
 *   Copyright (c) 2021-2027 by Geoffrey Merck F4FXL / KC3FRA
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

#include "DStarGatewayThread.h"
#include "DStarGatewayConfig.h"

#include <memory>

#ifdef USE_OPENDHT
class CDHTClient;
#endif

#ifdef USE_MQTT
#include "MQTTConnection.h"
#endif

class CDStarGatewayApp
{
private:
	CDStarGatewayConfig * m_config;
	CDStarGatewayThread * m_thread;
#ifdef USE_MQTT
	std::unique_ptr<CMQTTConnection> m_mqtt;
#endif
#ifdef USE_OPENDHT
	std::unique_ptr<CDHTClient> m_dhtClient;
#endif
	bool createThread();
	static CDStarGatewayApp * g_app;

public:
	CDStarGatewayApp(CDStarGatewayConfig * config);
	~CDStarGatewayApp();

	bool init();
	void run();

	static void sigHandlerFatal(int sig);
	static void sigHandlerExit(int sig);
	static void sigHandlerUSR(int sig);
	static void terminateHandler();
};
