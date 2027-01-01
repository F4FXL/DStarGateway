/*
 *   Copyright (C) 2010,2011,2012,2014 by Jonathan Naylor G4KLX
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

#include <map>
#include <string>
#include <vector>

#include "Defs.h"
#include "DTGNetwork.h"
#include "Config.h"
#include "LogSeverity.h"

enum IP_MODE {
	IPM_IPV4,
	IPM_IPV6,
	IPM_DUAL
};

typedef struct {
	IP_MODE ipMode;
	std::string address4;
	std::string address6;
	bool preferIPv6;
} TNetwork;

typedef struct {
	bool daemon;
	std::string pidFile;
	std::string user;
} TDaemon;

typedef struct {
	GATEWAY_TYPE type;
	std::string callsign;
	std::string hbAddress;
	unsigned int hbPort;
	std::string icomAddress;
	unsigned int icomPort;
	double latitude;
	double longitude;
	std::string description1;
	std::string description2;
	std::string url; 
	TEXT_LANG language;
} TGateway;

typedef struct {
	std::string band;
	std::string callsign;
	std::string reflector;
	std::string address;
	unsigned int port;
	HW_TYPE hwType;
	bool reflectorAtStartup;
	RECONNECT reflectorReconnect;
	bool dRatsEnabled;
	double frequency;
	double offset;
	double range;
	double latitude;
	double longitude;
	double agl;
	std::string description1;
	std::string description2;
	std::string url;
	unsigned char band1;
	unsigned char band2;
	unsigned char band3;
	unsigned int dtg;
} TRepeater;

typedef struct {
	std::string hostname;
	std::string username;
	std::string password;
	bool isQuadNet;
} TircDDB;

typedef struct {
	bool enabled;
	unsigned int port;
	std::vector<std::string> bootstrapNodes;
} TDHT;

typedef struct {
	std::string dataDir;
} Tpaths;

typedef struct {
	std::string downloadedHostFiles;
	std::string customHostsFiles;
	std::string jsonHostfileUrl;
	unsigned int downloadTimeout;
} THostsFiles;

typedef struct {
	std::string logDir;
#ifdef USE_MQTT
	LOG_SEVERITY mqttLevel;
#endif
	LOG_SEVERITY displayLevel;
	LOG_SEVERITY fileLevel;
	std::string fileRoot;
	bool fileRotate;
	unsigned int repeatThreshold;
	bool logIRCDDBTraffic;
} TLog;

typedef struct {
	bool enabled;
	std::string hostname;
	unsigned int port;
	std::string password;
	POSITION_SOURCE m_positionSource;
} TAPRS;

typedef struct {
	bool enabled;
	unsigned int maxDongles;
	std::string hostfileUrl;
} TDextra;

typedef struct {
	bool enabled;
	std::string login;
	unsigned int maxDongles;
	std::string hostfileUrl;
} TDplus;

typedef struct {
	bool enabled;
	std::string hostfileUrl;
} TDCS;

typedef struct {
	bool enabled;
} TDRats;

typedef struct {
	bool enabled;
	std::string hostfileUrl;
} TXLX;

typedef struct {
	bool enabled;
	unsigned int port;
	std::string login;
	std::string password;
} TRemote;

#ifdef USE_MQTT
typedef struct {
	bool enabled;
	std::string address;
	unsigned int port;
	unsigned int keepalive;
	bool authenticate;
	std::string username;
	std::string password;
	std::string name;
} TMQTT;
#endif

#ifdef USE_GPSD
typedef struct {
	std::string m_address;
	std::string m_port;
} TGPSD;
#endif

typedef struct {
	std::string whiteList;
	std::string blackList;
	std::string restrictList;
} TAccessControl;

class CDStarGatewayConfig {
public:
	CDStarGatewayConfig(const std::string &pathname);
	~CDStarGatewayConfig();

	bool load();
	void getNetwork(TNetwork & network) const;
	void getGateway(TGateway & gateway) const;
	bool getDTG(unsigned int number, TDTG& network) const;
	void getIrcDDB(unsigned int ircddbIndex, TircDDB & ircddb) const;
	unsigned int getIrcDDBCount() const;
	void getDHT(TDHT & dht) const;
	void getRepeater(unsigned int repeaterIndex, TRepeater & repeater) const;
	unsigned int getRepeaterCount() const;
	void getLog(TLog& log) const;
	void getPaths(Tpaths & paths) const;
	void getHostsFiles(THostsFiles & hostsFiles) const;
	void getAPRS(TAPRS & aprs) const;
	void getDExtra(TDextra & dextra) const;
	void getDPlus(TDplus & dplus) const;
	void getDCS(TDCS & dcs) const;
	void getRemote(TRemote & remote) const;
	void getXLX(TXLX & xlx) const;
#ifdef USE_MQTT
	void getMQTT(TMQTT& mqtt) const;
#endif
#ifdef USE_GPSD
	void getGPSD(TGPSD & gpsd) const;
#endif
	void getDaemon(TDaemon & gen) const;
	void getAccessControl(TAccessControl & accessControl) const;
	void getDRats(TDRats & drats) const;

private:
	bool open(CConfig & cfg);
	bool loadNetwork(const std::string& section, const CConfig & cfg);
	bool loadGateway(const std::string& section, const CConfig & cfg);
	bool loadIrcDDB(const CConfig & cfg);
	bool loadDTG(const CConfig& cfg);
	bool loadDHT(const CConfig & cfg);
	bool loadRepeaters(const CConfig & cfg);
	bool loadLog(const CConfig & cfg);
	bool loadPaths(const CConfig & cfg);
	bool loadHostsFiles(const CConfig & cfg);
	bool loadAPRS(const CConfig & cfg);
	bool loadDextra(const CConfig & cfg);
	bool loadDPlus(const CConfig & cfg);
	bool loadDCS(const CConfig & cfg);
	bool loadRemote(const CConfig & cfg);
	bool loadXLX(const CConfig & cfg);
#ifdef USE_MQTT
	bool loadMQTT(const CConfig& cfg);
#endif
#ifdef USE_GPSD
	bool loadGPSD(const CConfig & cfg);
#endif
	bool loadDaemon(const CConfig & cfg);
	bool loadAccessControl(const CConfig & cfg);
	bool loadDRats(const CConfig & cfg);

	std::string m_fileName;
	TGateway m_gateway;
	TNetwork m_network;
	Tpaths m_paths;
	THostsFiles m_hostsFiles;
	TAPRS m_aprs;
	TDextra m_dextra;
	TDplus m_dplus;
	TDCS m_dcs;
	TRemote m_remote;
	TXLX m_xlx;
	TLog m_log;
#ifdef USE_MQTT
	TMQTT m_mqtt;
#endif
#ifdef USE_GPSD
	TGPSD m_gpsd;
#endif
	TDaemon m_daemon;
	TAccessControl m_accessControl;
	TDRats m_drats;
	TDHT m_dht{};

	std::map<unsigned int, TDTG> m_dtg;
	std::vector<TRepeater *> m_repeaters;
	std::vector<TircDDB *> m_ircDDB;
};
