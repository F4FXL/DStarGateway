/*
 *   Copyright (C) 2010,2011,2012 by Jonathan Naylor G4KLX
 *   Copyright (c) 2017 by Thomas A. Early N7TAE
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

#include <boost/algorithm/string/predicate.hpp>
#ifdef USE_MQTT
#include <mosquitto.h>
#endif
#include <map>
#include <vector>
#include <string>
#include <sstream>
#include <iostream>
#include <boost/algorithm/string.hpp>

#include "Utils.h"
#include "DStarGatewayConfig.h"
#include "LogConfig.h"
#include "IPAddress.h"
#include "DStarDefines.h"
#include "Log.h"

namespace {
const std::map<std::string, std::string> sectionAliases = {
	{"Gateway",       "General"},
	{"Repeater_1",    "Repeater 1"},
	{"Repeater_2",    "Repeater 2"},
	{"Repeater_3",    "Repeater 3"},
	{"Repeater_4",    "Repeater 4"},
	{"IRCDDB_1",      "IRCDDB 1"},
	{"IRCDDB_2",      "IRCDDB 2"},
	{"IRCDDB_3",      "IRCDDB 3"},
	{"IRCDDB_4",	  "IRCDDB 4"},
	{"DTG_1",         "DTG 1"},
	{"DTG_2",         "DTG 2"},
	{"DTG_3",         "DTG 3"},
	{"DTG_4",         "DTG 4"},
	{"DRATS",         "D-RATS"},
	{"HostsFiles",    "Hosts Files"},
	{"AccessControl", "Access Control"},
	{"DPlus",         "D-Plus"},
	{"Remote",        "Remote Commands"}
};

// The first name is the default when none of the keys is present.
const std::vector<std::string> hostDirectoryKeys = {"downloadedHostsFiles", "HostsFiles"};
const std::vector<std::string> downloadTimerKeys = {"downloadTimer", "ReloadTime", "ReloadTimer"};

bool checkSections(const CConfig& cfg)
{
	bool valid = true;
	for (const auto& [name, alias] : sectionAliases) {
		if (cfg.hasSection(name) && cfg.hasSection(alias)) {
			CLog::logError("Configuration error: use either [%s] or [%s], not both", name.c_str(), alias.c_str());
			valid = false;
		}
	}
	return valid;
}

std::string selectSection(const CConfig& cfg, const std::string& name)
{
	const auto it = sectionAliases.find(name);
	return it != sectionAliases.end() && cfg.hasSection(it->second) ? it->second : name;
}

bool checkKeys(const CConfig& cfg, const std::string& section, const std::vector<std::string>& keys)
{
	std::string found;
	for (const auto& key : keys) {
		if (!cfg.hasKey(section, key))
			continue;

		if (!found.empty()) {
			CLog::logError("Configuration error: [%s] contains both %s and %s", section.c_str(), found.c_str(), key.c_str());
			return false;
		}
		found = key;
	}
	return true;
}

bool checkKeyAliases(const CConfig& cfg)
{
	const std::string section = selectSection(cfg, "HostsFiles");
	bool valid = checkKeys(cfg, section, hostDirectoryKeys);
	valid = checkKeys(cfg, section, downloadTimerKeys) && valid;
	return valid;
}

std::string selectKey(const CConfig& cfg, const std::string& section, const std::vector<std::string>& keys)
{
	for (const auto& key : keys) {
		if (cfg.hasKey(section, key))
			return key;
	}
	return keys.front();
}

bool readIPAddress(const CConfig& cfg, const std::string& section, const std::string& key,
                   std::string& value, const std::string& defaultValue)
{
	if (!cfg.getValue(section, key, value, 0U, 255U, defaultValue))
		return false;

	if (!CIPAddress(value).isValid()) {
		CLog::logError("Configuration error: %s.%s requires an IPv4 or IPv6 literal, got '%s'",
			section.c_str(), key.c_str(), value.c_str());
		return false;
	}
	return true;
}
}

CDStarGatewayConfig::CDStarGatewayConfig(const std::string &pathname)
: m_fileName(pathname)
{

}

bool CDStarGatewayConfig::load()
{
	bool ret = false;
	CLog::logInfo("Loading Configuration from %s", m_fileName.c_str());
	CConfig cfg(m_fileName);

	ret = open(cfg) && checkSections(cfg) && checkKeyAliases(cfg);
	if(ret) {
		const std::string section = selectSection(cfg, "Gateway");
		ret = loadGateway(section, cfg);
		ret = loadNetwork(section, cfg) && ret;
		ret = loadIrcDDB(cfg) && ret;
#if defined(USE_OPENDHT)
		ret = loadDHT(cfg) && ret;
#endif
		ret = loadDTG(cfg) && ret;
		ret = loadRepeaters(cfg) && ret;
		ret = loadPaths(cfg) && ret;
		ret = loadHostsFiles(cfg) && ret;
#ifdef USE_MQTT
		ret = loadMQTT(cfg) && ret;
#endif
		ret = loadLog(cfg) && ret;
		ret = loadAPRS(cfg) && ret;
		ret = loadDextra(cfg) && ret;
		ret = loadDCS(cfg) && ret;
		ret = loadDPlus(cfg) && ret;
		ret = loadRemote(cfg) && ret;
		ret = loadXLX(cfg) && ret;
#ifdef USE_GPSD
		ret = loadGPSD(cfg) && ret;
#endif
		ret = loadDaemon(cfg) && ret;
		ret = loadAccessControl(cfg) && ret;
		ret = loadDRats(cfg) && ret;
	}

	if(ret) {
		//properly size values
		m_gateway.callsign.resize(LONG_CALLSIGN_LENGTH - 1U, ' ');
		m_gateway.callsign.push_back('G');
	}
	else {
		CLog::logError("Loading Configuration from %s failed", m_fileName.c_str());
	}

	return ret;
}

bool CDStarGatewayConfig::loadDaemon(const CConfig & cfg)
{
	bool ret = cfg.getValue("daemon", "daemon", m_daemon.daemon, false);
	ret = cfg.getValue("daemon", "pidfile", m_daemon.pidFile, 0, 1024, "") && ret;
	ret = cfg.getValue("daemon", "user", m_daemon.user, 0, 1024, "") && ret;
	return ret;
}

bool CDStarGatewayConfig::loadXLX(const CConfig & cfg)
{
	bool ret = cfg.getValue("xlx", "enabled", m_xlx.enabled, true);
	ret = cfg.getValue("xlx", "hostfileUrl", m_xlx.hostfileUrl, 0, 1024, "") && ret;

	m_xlx.enabled = m_xlx.enabled;

	return ret;
}

bool CDStarGatewayConfig::loadRemote(const CConfig & cfg)
{
	const std::string section = selectSection(cfg, "Remote");
	bool ret = cfg.getValue(section, "enabled", m_remote.enabled, false);
	ret = cfg.getValue(section, "port", m_remote.port, 1U, 65535U, 4242U) && ret;
	ret = cfg.getValue(section, "password", m_remote.password, 0, 1024, "") && ret;

	// A Pi-Star [Remote Commands] section can enable MQTT without a UDP password.
	bool available = !m_remote.password.empty();
#ifdef USE_MQTT
	available = available || m_mqtt.enabled;
#endif
	m_remote.enabled = m_remote.enabled && available;

	return ret;
}

bool CDStarGatewayConfig::loadDextra(const CConfig & cfg)
{
	bool ret = cfg.getValue("dextra", "enabled", m_dextra.enabled, true);
	ret = cfg.getValue("dextra", "maxDongles", m_dextra.maxDongles, 1U, 5U, 5U) && ret;
	ret = cfg.getValue("dextra", "hostfileUrl", m_dextra.hostfileUrl, 0, 1024, "") && ret;
	return ret;
}

bool CDStarGatewayConfig::loadDPlus(const CConfig & cfg)
{
	const std::string section = selectSection(cfg, "DPlus");
	bool ret = cfg.getValue(section, "enabled", m_dplus.enabled, true);
	ret = cfg.getValue(section, "maxDongles", m_dplus.maxDongles, 1U, 5U, 5U) && ret;
	ret = cfg.getValue(section, "login", m_dplus.login, 0, LONG_CALLSIGN_LENGTH, m_gateway.callsign) && ret;
	ret = cfg.getValue(section, "hostfileUrl", m_dplus.hostfileUrl, 0, 1024, "") && ret;

	m_dplus.enabled = m_dplus.enabled && !m_dplus.login.empty();
	m_dplus.login = CUtils::ToUpper(m_dplus.login);

	return ret;
}

bool CDStarGatewayConfig::loadDCS(const CConfig & cfg)
{
	bool ret = cfg.getValue("dcs", "enabled", m_dcs.enabled, true);
	ret = cfg.getValue("dcs", "hostfileUrl", m_dcs.hostfileUrl, 0, 1024, "") && ret;
	return ret;
}

bool CDStarGatewayConfig::loadAPRS(const CConfig & cfg)
{
	bool ret = cfg.getValue("aprs", "enabled", m_aprs.enabled, false);
	ret = cfg.getValue("aprs", "port", m_aprs.port, 1U, 65535U, 14580U) && ret;
	ret = cfg.getValue("aprs", "hostname", m_aprs.hostname, 0, 1024, "rotate.aprs2.net") && ret;
	ret = cfg.getValue("aprs", "password", m_aprs.password, 0U, 30U, "") && ret;
#ifdef USE_GPSD
	std::string positionSource;
	ret = cfg.getValue("aprs", "positionSource", positionSource, "fixed", {"fixed", "gpsd"}) && ret;
	if(ret) {
		if(positionSource == "fixed")	m_aprs.m_positionSource = POSSRC_FIXED;
		else if(positionSource == "gpsd")	m_aprs.m_positionSource = POSSRC_GPSD;
	}
#else
	m_aprs.m_positionSource = POSSRC_FIXED;
#endif

	m_aprs.enabled = m_aprs.enabled && !m_aprs.password.empty();

	return ret;
}

#ifdef USE_MQTT
bool CDStarGatewayConfig::loadMQTT(const CConfig& cfg)
{
	m_mqtt = {};
	if (!cfg.getValue("MQTT", "enabled", m_mqtt.enabled, true))
		return false;
	if (!m_mqtt.enabled)
		return true;

	bool ret = cfg.getValue("MQTT", "address", m_mqtt.address, 0U, 255U, "127.0.0.1");
	ret = cfg.getValue("MQTT", "port", m_mqtt.port, 1U, 65535U, 1883U) && ret;
	ret = cfg.getValue("MQTT", "keepalive", m_mqtt.keepalive, 0U, 65535U, 60U) && ret;
	if (m_mqtt.keepalive > 0U && m_mqtt.keepalive < 5U) {
		CLog::logError("Configuration error: MQTT.keepalive must be zero or at least 5 seconds");
		ret = false;
	}
	ret = cfg.getValue("MQTT", "authenticate", m_mqtt.authenticate, false) && ret;
	if (m_mqtt.authenticate) {
		ret = cfg.getValue("MQTT", "username", m_mqtt.username, 1U, 1024U, "") && ret;
		ret = cfg.getValue("MQTT", "password", m_mqtt.password, 0U, 1024U, "") && ret;
	}

	ret = cfg.getValue("MQTT", "name", m_mqtt.name, 0U, 255U, "dstar-gateway") && ret;
	if (ret && mosquitto_pub_topic_check(m_mqtt.name.c_str()) != MOSQ_ERR_SUCCESS) {
		CLog::logError("Configuration error: MQTT.name must be a valid MQTT topic prefix");
		return false;
	}
	return ret;
}
#endif

bool CDStarGatewayConfig::loadLog(const CConfig & cfg)
{
	bool ret = cfg.getValue("log", "path", m_log.logDir, 0, 2048, "/var/log/dstargateway/");
	if(ret && m_log.logDir[m_log.logDir.length() - 1] != '/') {
		m_log.logDir.push_back('/');
	}

	ret = cfg.getValue("log", "fileRoot", m_log.fileRoot, 0, 64, "dstargateway") && ret;
	ret = cfg.getValue("log", "fileRotate", m_log.fileRotate, true) && ret;

	ret = CLogConfig::getLevel(cfg, "log", "fileLevel", m_log.fileLevel) && ret;
	ret = CLogConfig::getLevel(cfg, "log", "displayLevel", m_log.displayLevel) && ret;
#ifdef USE_MQTT
	m_log.mqttLevel = LOG_NONE;
	if (m_mqtt.enabled) {
		// Keep legacy configurations quiet while retaining Pi-Star's default with [MQTT].
		const auto defaultLevel = cfg.hasSection("MQTT") ? LOG_INFO : LOG_NONE;
		ret = CLogConfig::getLevel(cfg, "log", "mqttLevel", m_log.mqttLevel, defaultLevel) && ret;
	}
#endif

	ret = cfg.getValue("log", "logIRCDDBTraffic", m_log.logIRCDDBTraffic, false) && ret;

	std::string thresholdStr;
	ret = cfg.getValue("log", "repeatthreshold", thresholdStr, "2", {"disabled", "1", "2", "3", "4","5", "6", "7", "8", "9", "10"}) && ret;
	if(thresholdStr == "disabled") m_log.repeatThreshold = 0;
	else m_log.repeatThreshold = ::atoi(thresholdStr.c_str());

	return ret;
}

bool CDStarGatewayConfig::loadPaths(const CConfig & cfg)
{
	bool ret = cfg.getValue("paths", "data", m_paths.dataDir, 0, 2048, "/usr/local/share/dstargateway.d/");

	if(ret && m_paths.dataDir[m_paths.dataDir.length() - 1] != '/') {
		m_paths.dataDir.push_back('/');
	}

	//TODO 20211226 check if directory are accessible

	return ret;
}

bool CDStarGatewayConfig::loadHostsFiles(const CConfig & cfg)
{
	const std::string section = selectSection(cfg, "HostsFiles");
	const std::string directory = selectKey(cfg, section, hostDirectoryKeys);
	const std::string timer = selectKey(cfg, section, downloadTimerKeys);
	bool ret = cfg.getValue(section, directory, m_hostsFiles.downloadedHostFiles, 0, 2048, "/usr/local/share/dstargateway.d/");
	ret = cfg.getValue(section, "customHostsfiles", m_hostsFiles.customHostsFiles, 0, 2048, "/usr/local/share/dstargateway.d/hostsfiles.d/") && ret;
	ret = cfg.getValue(section, "jsonHostfileUrl", m_hostsFiles.jsonHostfileUrl, 0, 1024, "") && ret;
	ret = cfg.getValue(section, timer, m_hostsFiles.downloadTimeout, 24U, 0xffffffffU, 72U) && ret;
	if (!ret)
		return false;

	if (m_hostsFiles.downloadedHostFiles.back() != '/')
		m_hostsFiles.downloadedHostFiles.push_back('/');
	if (m_hostsFiles.customHostsFiles.back() != '/')
		m_hostsFiles.customHostsFiles.push_back('/');

	return true;
}

bool CDStarGatewayConfig::loadDTG(const CConfig& cfg)
{
	m_dtg.clear();
	for (unsigned int number = 1U; number <= 4U; ++number) {
		const std::string section = selectSection(cfg, "DTG_" + std::to_string(number));
		bool enabled;
		if (!cfg.getValue(section, "enabled", enabled, false))
			return false;
		if (!enabled)
			continue;

		TDTG network{};
		if (!cfg.getValue(section, "name", network.name, 1U, 7U, "") ||
		    !cfg.getValue(section, "address", network.address, 1U, 1024U, "") ||
		    !cfg.getValue(section, "port", network.port, 1U, 65535U, 30071U) ||
		    !cfg.getValue(section, "password", network.password, 1U, 1024U, ""))
			return false;

		for (const auto& [id, other] : m_dtg) {
			if (boost::algorithm::iequals(network.name, other.name)) {
				CLog::logError("Configuration error: %s.name duplicates DTG_%u.name", section.c_str(), id);
				return false;
			}
		}

		// Keep the section number even when earlier networks are disabled.
		m_dtg.emplace(number, network);
	}
	return true;
}

bool CDStarGatewayConfig::getDTG(unsigned int number, TDTG& network) const
{
	const auto it = m_dtg.find(number);
	if (it == m_dtg.end())
		return false;

	network = it->second;
	return true;
}

bool CDStarGatewayConfig::loadRepeaters(const CConfig & cfg)
{
	bool validAddresses = true;
	m_repeaters.clear();
	for(unsigned int i = 0; i < 4; i++) {
		const std::string section = selectSection(cfg, "Repeater_" + std::to_string(i + 1U));
		bool repeaterEnabled;

		bool ret = cfg.getValue(section, "enabled", repeaterEnabled, false);
		if(!ret || !repeaterEnabled)
			continue;
		
		unsigned int dtg;
		if (!cfg.getValue(section, "dtg", dtg, 0U, 4U, 0U))
			return false;
		if (dtg != 0U && m_dtg.count(dtg) == 0U) {
			const std::string network = selectSection(cfg, "DTG_" + std::to_string(dtg));
			if (!cfg.hasSection(network)) {
				CLog::logError("Configuration error: %s.dtg refers to missing %s", section.c_str(), network.c_str());
				return false;
			}

			// Keep the module active when its DTG network is disabled.
			dtg = 0U;
		}

		TRepeater * repeater = new TRepeater;
		repeater->dtg = dtg;
		ret = cfg.getValue(section, "band", repeater->band, 1, 2, "B") && ret;
		ret = cfg.getValue(section, "callsign", repeater->callsign, 0, LONG_CALLSIGN_LENGTH - 1, m_gateway.callsign);
		ret = cfg.getValue(section, "port", repeater->port, 1U, 65535U, 20011U) && ret;

		std::string hwType;
		ret = cfg.getValue(section, "type", hwType, "", {"hb", "icom", "dummy"}) && ret;
		if(ret) {
			if(hwType == "hb") 			repeater->hwType = HW_HOMEBREW;
			else if(hwType == "icom")	repeater->hwType = HW_ICOM;
			else if(hwType == "dummy")	repeater->hwType = HW_DUMMY;
		}

		// Dummy modules need a valid endpoint for registration but have no UDP controller.
		if (ret && repeater->hwType == HW_DUMMY) {
			if (!readIPAddress(cfg, section, "address", repeater->address, "127.0.0.1")) {
				CLog::logError("Configuration error: %s.address (%s) must be a valid IPv4 or IPv6 literal for dummy modules", section.c_str(), repeater->address.c_str());
				validAddresses = false;
				ret = false;
			}
		} else if (ret) {
			const bool hb = repeater->hwType == HW_HOMEBREW;
			const std::string& local = hb ? m_gateway.hbAddress : m_gateway.icomAddress;
			const CIPAddress bindAddress(local);
			const char* loopback = bindAddress.isIPv6() ? "::1" : "127.0.0.1";
			if (!readIPAddress(cfg, section, "address", repeater->address, loopback)) {
				validAddresses = false;
				ret = false;
			} else if (bindAddress.isValid() && CIPAddress(repeater->address).isIPv6() != bindAddress.isIPv6()) {
				CLog::logError("Configuration error: %s.address (%s) and %s (%s) must use the same IP family", section.c_str(), repeater->address.c_str(), hb ? "hbAddress" : "icomAddress", local.c_str());
				validAddresses = false;
				ret = false;
			}
		}

		ret = cfg.getValue(section, "reflector", repeater->reflector, 0, LONG_CALLSIGN_LENGTH, "") && ret;
		ret = cfg.getValue(section, "reflectorAtStartup", repeater->reflectorAtStartup, !repeater->reflector.empty()) && ret;

		std::string reconnect;
		ret = cfg.getValue(section, "reflectorReconnect", reconnect, "never", {"never", "fixed", "5", "10", "15", "20", "25", "30", "60", "90", "120", "180"}) && ret;
		if(ret) {
			if(reconnect == "never")		repeater->reflectorReconnect = RECONNECT_NEVER;
			else if(reconnect == "5")		repeater->reflectorReconnect = RECONNECT_5MINS;
			else if(reconnect == "10")		repeater->reflectorReconnect = RECONNECT_10MINS;
			else if(reconnect == "15")		repeater->reflectorReconnect = RECONNECT_15MINS;
			else if(reconnect == "20")		repeater->reflectorReconnect = RECONNECT_20MINS;
			else if(reconnect == "25")		repeater->reflectorReconnect = RECONNECT_25MINS;
			else if(reconnect == "30")		repeater->reflectorReconnect = RECONNECT_30MINS;
			else if(reconnect == "60")		repeater->reflectorReconnect = RECONNECT_60MINS;
			else if(reconnect == "90")		repeater->reflectorReconnect = RECONNECT_90MINS;
			else if(reconnect == "120")		repeater->reflectorReconnect = RECONNECT_120MINS;
			else if(reconnect == "180")		repeater->reflectorReconnect = RECONNECT_180MINS;
			else if(reconnect == "fixed")	repeater->reflectorReconnect = RECONNECT_FIXED;
		}

		ret = cfg.getValue(section, "frequency", repeater->frequency, 0.0, 1500.0, 434.0) && ret;	
		ret = cfg.getValue(section, "offset", repeater->offset, -50.0, 50.0, 0.0) && ret;
		ret = cfg.getValue(section, "rangeKm", repeater->range, 0.0, 3000.0, 0.0) && ret;
		ret = cfg.getValue(section, "latitude", repeater->latitude, -90.0, 90.0, m_gateway.latitude) && ret;
		ret = cfg.getValue(section, "longitude", repeater->longitude, -180.0, 180.0, m_gateway.longitude) && ret;
		ret = cfg.getValue(section, "agl", repeater->agl, 0, 1000.0, 0.0) && ret;
		ret = cfg.getValue(section, "description1", repeater->description1, 0, 1024, m_gateway.description1) && ret;
		ret = cfg.getValue(section, "description2", repeater->description2, 0, 1024, m_gateway.description2) && ret;
		ret = cfg.getValue(section, "url", repeater->url, 0, 1024, m_gateway.url) && ret;;
		ret = cfg.getValue(section, "band1", repeater->band1, 0, 255, 0) && ret;
		ret = cfg.getValue(section, "band2", repeater->band2, 0, 255, 0) && ret;
		ret = cfg.getValue(section, "band3", repeater->band3, 0, 255, 0) && ret;

		if(ret) {
			m_repeaters.push_back(repeater);
		}
		else {
			delete repeater;
		}
	}

	if (!validAddresses)
		return false;

	if(m_repeaters.size() == 0U) {
		CLog::logError("Configuration error: no repeaters configured !");
		return false;
	}

	return true;
}

bool CDStarGatewayConfig::loadIrcDDB(const CConfig & cfg)
{
	bool ret = true;
	for(unsigned int i = 0; i < 4; i++) {
		const std::string section = selectSection(cfg, "IRCDDB_" + std::to_string(i + 1U));
		bool ircEnabled;

		ret = cfg.getValue(section, "enabled", ircEnabled, false) && ret;
		if(!ircEnabled)
			continue;
		
		TircDDB * ircddb = new TircDDB;
		ret = cfg.getValue(section, "hostname", ircddb->hostname, 0, 1024, "ircv4.openquad.net") && ret;
		ircddb->isQuadNet = boost::algorithm::icontains(ircddb->hostname, "openquad");
		ret = cfg.getValue(section, "username", ircddb->username, 0, LONG_CALLSIGN_LENGTH - 1, m_gateway.callsign) && ret;
		ret = cfg.getValue(section, "password", ircddb->password, 0, 1024, "") && ret;

		if(ret) {
			m_ircDDB.push_back(ircddb);
		}
		else {
			delete ircddb;
		}
	}

	return ret;
}

bool CDStarGatewayConfig::loadDHT(const CConfig & cfg)
{
	bool ret = true;
	constexpr unsigned int DHT_PORT = 42420U;
	bool dhtEnabled;
	ret = cfg.getValue("DHT", "enabled", dhtEnabled, false) && ret;

	m_dht.enabled = dhtEnabled;
	ret = cfg.getValue("DHT", "port", m_dht.port, 1U, 65535U, DHT_PORT) && ret;

	m_dht.bootstrapNodes.clear();
	
	auto splitBootstrapNodes = [](const std::string& str) -> std::vector<std::string> {
		std::vector<std::string> nodes;
		std::stringstream ss(str);
		std::string node;

		while(std::getline(ss, node, ',')) {
			CUtils::Trim(node);
			if(!node.empty()) {
				std::vector<std::string> nodeparts;
				boost::split(nodeparts, node, boost::is_any_of(":"));
				if(nodeparts.size() == 2) {
					std::string host = nodeparts[0];
					std::string portStr = nodeparts[1];
					CUtils::Trim(host);
					CUtils::Trim(portStr);
					if(!host.empty() && !portStr.empty()) {
						try {
							unsigned int port = std::stoul(portStr);
							if(port >= 1 && port <= 65535) {
								nodes.push_back(host + ":" + std::to_string(port));		
							}
							else {
								CLog::logWarning("Invalid DHT bootstrap node port: %s", portStr.c_str());
							}
						}
						catch(const std::exception& e) {
							CLog::logWarning("Invalid DHT bootstrap node port: %s", portStr.c_str());
						
						}
					}
				}
			}
		}

		return nodes;
	};

	std::string bootstrapNodes;
	ret = cfg.getValue("DHT", "bootstrapNodes", bootstrapNodes, 0, 2048, "dstargateway.digital:42420") && ret;
	if(!bootstrapNodes.empty()) {
		m_dht.bootstrapNodes = splitBootstrapNodes(bootstrapNodes);
	}

	m_dht.bootstrapNodes.push_back("dstargateway.digital:42420");//always push default node to ensure at least one valid node is present

	return ret;
}

bool CDStarGatewayConfig::loadNetwork(const std::string& section, const CConfig & cfg)
{
	std::string mode, legacy, address4, address6;
	bool ret = cfg.getValue(section, "ipMode", mode, "dual", {"ipv4", "ipv6", "dual"});
	ret = cfg.getValue(section, "address", legacy, 0, 255, "") && ret;
	ret = cfg.getValue(section, "address4", address4, 0, 255, "") && ret;
	ret = cfg.getValue(section, "address6", address6, 0, 255, "::") && ret;
	ret = cfg.getValue(section, "preferIPv6", m_network.preferIPv6, true) && ret;
	if (!ret)
		return false;

	if (mode == "dual")
		m_network.ipMode = IPM_DUAL;
	else if (mode == "ipv6")
		m_network.ipMode = IPM_IPV6;
	else
		m_network.ipMode = IPM_IPV4;

	if (address4.empty())
		address4 = legacy.empty() ? "0.0.0.0" : legacy;
	else if (!legacy.empty())
		CLog::logWarning("%s.address4 overrides %s.address", section.c_str(), section.c_str());

	if (!CIPAddress(address4).isIPv4()) {
		CLog::logError("%s.address4 (legacy address) requires an IPv4 literal: %s", section.c_str(), address4.c_str());
		return false;
	}
	if (!CIPAddress(address6).isIPv6()) {
		CLog::logError("%s.address6 requires an IPv6 literal: %s", section.c_str(), address6.c_str());
		return false;
	}
	// Empty strings disable the corresponding family in the two-address UDP API.
	m_network.address4 = m_network.ipMode == IPM_IPV6 ? "" : address4;
	m_network.address6 = m_network.ipMode == IPM_IPV4 ? "" : address6;
	return true;
}

bool CDStarGatewayConfig::loadGateway(const std::string& section, const CConfig & cfg)
{
	bool ret = cfg.getValue(section, "callsign", m_gateway.callsign, 3, 8, "");
	ret = readIPAddress(cfg, section, "hbAddress", m_gateway.hbAddress, "127.0.0.1") && ret;
	ret = cfg.getValue(section, "hbPort", m_gateway.hbPort, 1U, 65535U, 20010U) && ret;
	ret = readIPAddress(cfg, section, "icomAddress", m_gateway.icomAddress, "127.0.0.1") && ret;
	ret = cfg.getValue(section, "icomPort", m_gateway.icomPort, 1U, 65535U, 20000U) && ret;
	ret = cfg.getValue(section, "latitude", m_gateway.latitude, -90.0, 90.0, 0.0) && ret;
	ret = cfg.getValue(section, "longitude", m_gateway.longitude, -180.0, 180.0, 0.0) && ret;
	ret = cfg.getValue(section, "description1", m_gateway.description1, 0, 1024, "") && ret;
	ret = cfg.getValue(section, "description2", m_gateway.description2, 0, 1024, "") && ret;
	ret = cfg.getValue(section, "url", m_gateway.url, 0, 1024, "") && ret;
	
	std::string type;
	ret = cfg.getValue(section, "type", type, "repeater", {"repeater", "hotspot"}) && ret;
	if(type == "repeater")		m_gateway.type = GT_REPEATER;
	else if(type == "hotspot")	m_gateway.type = GT_HOTSPOT;

	std::string lang;
	ret = cfg.getValue(section, "language", lang, "english_uk",
						{"english_uk", "deutsch", "dansk", "francais", "francais_2", "italiano", "polski",
						"english_us", "espanol", "svenska", "nederlands_nl", "nederlands_be", "norsk", "portugues"}) && ret;;
	if(lang == "english_uk")		m_gateway.language = TL_ENGLISH_UK;
	else if(lang == "deutsch")		m_gateway.language = TL_DEUTSCH;
	else if(lang == "dansk")		m_gateway.language = TL_DANSK;
	else if(lang == "francais")		m_gateway.language = TL_FRANCAIS;
	else if(lang == "francais_2")	m_gateway.language = TL_FRANCAIS_2;
	else if(lang == "italiano") 	m_gateway.language = TL_ITALIANO;
	else if(lang == "polski")		m_gateway.language = TL_POLSKI;
	else if(lang == "english_us")	m_gateway.language = TL_ENGLISH_US;
	else if(lang == "espanol")		m_gateway.language = TL_ESPANOL;
	else if(lang == "svenska")		m_gateway.language = TL_SVENSKA;
	else if(lang == "nederlands_nl")m_gateway.language = TL_NEDERLANDS_NL;
	else if(lang == "nederlands_be")m_gateway.language = TL_NEDERLANDS_BE;
	else if(lang == "norsk")		m_gateway.language = TL_NORSK;
	else if(lang == "portugues")	m_gateway.language = TL_PORTUGUES;

	CUtils::ToUpper(m_gateway.callsign);
	CUtils::clean(m_gateway.description1, "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789 .,&*()-+=@/?:;");
	CUtils::clean(m_gateway.description2, "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789 .,&*()-+=@/?:;");
	CUtils::clean(m_gateway.url, 		  "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789 .,&*()-+=@/?:;");

	return ret;
}

#ifdef USE_GPSD
bool CDStarGatewayConfig::loadGPSD(const CConfig & cfg)
{
	bool ret = cfg.getValue("gpsd", "address", m_gpsd.m_address, 0U, 255U, "127.0.0.1");
	ret = cfg.getValue("gpsd", "port", m_gpsd.m_port, 0U, 5U, "2947") && ret;

	return ret;
}
#endif

bool CDStarGatewayConfig::loadAccessControl(const CConfig & cfg)
{
	const std::string section = selectSection(cfg, "AccessControl");
	bool ret = cfg.getValue(section, "whiteList", m_accessControl.whiteList, 0U, 2048U, "");
	ret = cfg.getValue(section, "blackList", m_accessControl.blackList, 0U, 2048U, "") && ret;
	ret = cfg.getValue(section, "restrictList", m_accessControl.restrictList, 0U, 2048U, "") && ret;
	
	return ret;
}

bool CDStarGatewayConfig::loadDRats(const CConfig & cfg)
{
	const std::string section = selectSection(cfg, "DRATS");
	bool ret = cfg.getValue(section, "enabled", m_drats.enabled, false);

	return ret;
}

bool CDStarGatewayConfig::open(CConfig & cfg)
{
	try {
		return cfg.load();
	}
	catch(...) {
		CLog::logError("Can't read %s\n", m_fileName.c_str());
		return false;
	}
	return true;
}

CDStarGatewayConfig::~CDStarGatewayConfig()
{
	while (m_repeaters.size()) {
		delete m_repeaters.back();
		m_repeaters.pop_back();
	}

	while(m_ircDDB.size()) {
		delete m_ircDDB.back();
		m_ircDDB.pop_back();
	}
}

void CDStarGatewayConfig::getNetwork(TNetwork & network) const
{
	network = m_network;
}

void CDStarGatewayConfig::getGateway(TGateway & gateway) const
{
	gateway = m_gateway;
}

void CDStarGatewayConfig::getIrcDDB(unsigned int ircddb, TircDDB & ircDDB) const
{
	ircDDB = *(m_ircDDB[ircddb]);
}

unsigned int CDStarGatewayConfig::getRepeaterCount() const
{
	return m_repeaters.size();
}

unsigned int CDStarGatewayConfig::getIrcDDBCount() const
{
	return m_ircDDB.size();
}

void CDStarGatewayConfig::getDHT(TDHT & dht) const
{
	dht = m_dht;
}

void CDStarGatewayConfig::getRepeater(unsigned int index, TRepeater & repeater) const
{
	repeater = *(m_repeaters[index]);
}

void CDStarGatewayConfig::getLog(TLog & log) const
{
	log = m_log;
}

void CDStarGatewayConfig::getPaths(Tpaths & paths) const
{
	paths = m_paths;
}

void CDStarGatewayConfig::getHostsFiles(THostsFiles & hostsFiles) const
{
	hostsFiles = m_hostsFiles;
}

void CDStarGatewayConfig::getAPRS(TAPRS & aprs) const
{
	aprs = m_aprs;
}

void CDStarGatewayConfig::getDExtra(TDextra & dextra) const
{
	dextra = m_dextra;
}

void CDStarGatewayConfig::getDPlus(TDplus & dplus) const
{
	dplus = m_dplus;
}

void CDStarGatewayConfig::getDCS(TDCS & dcs) const
{
	dcs = m_dcs;
}

void CDStarGatewayConfig::getRemote(TRemote & remote) const
{
	remote = m_remote;
}

void CDStarGatewayConfig::getXLX(TXLX & xlx) const
{
	xlx = m_xlx;
}

#ifdef USE_MQTT
void CDStarGatewayConfig::getMQTT(TMQTT& mqtt) const
{
	mqtt = m_mqtt;
}
#endif

#ifdef USE_GPSD
void CDStarGatewayConfig::getGPSD(TGPSD & gpsd) const
{
	gpsd = m_gpsd;
}
#endif

void CDStarGatewayConfig::getDaemon(TDaemon & gen) const
{
	gen = m_daemon;
}

void CDStarGatewayConfig::getAccessControl(TAccessControl & accessControl) const
{
	accessControl = m_accessControl;
}

void CDStarGatewayConfig::getDRats(TDRats & drats) const
{
	drats = m_drats;
}