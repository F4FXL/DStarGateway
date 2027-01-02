/*
 *   Copyright (C) 2010,2011 by Jonathan Naylor G4KLX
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

#include <sys/types.h>
#include <sys/stat.h>
#include <fcntl.h>
#include <string>
#include <iostream>
#include <vector>
#include <signal.h>
#include <exception>
#include <cassert>
#include <unistd.h>
#ifdef DEBUG_DSTARGW
#include <boost/stacktrace.hpp>
#endif
#ifdef USE_OPENDHT
#include <boost/algorithm/string/join.hpp>
#include "DHTClient.h"
#endif
#include "DStarGatewayDefs.h"
#include "DStarGatewayConfig.h"
#include "DStarGatewayApp.h"
#ifdef USE_MQTT
#include "LogMQTTTarget.h"
#endif
#include "VersionInfo.h"
#include "IRCDDBMultiClient.h"
#include "IRCDDBClient.h"
#include "Utils.h"
#include "RepeaterProtocolHandlerFactory.h"
#include "RepeaterHandler.h"
#include "DStarDefines.h"
#include "Log.h"
#include "LogFileTarget.h"
#include "LogConsoleTarget.h"
#include "APRSGPSDIdFrameProvider.h"
#include "APRSFixedIdFrameProvider.h"
#include "Daemon.h"
#include "APRSISHandlerThread.h"
#include "DummyAPRSHandlerThread.h"
#include "HostsFilesManager.h"

CDStarGatewayApp * CDStarGatewayApp::g_app = nullptr;

#ifdef UNIT_TESTS
int fakemain(int argc, char *argv[])
#else
int main(int argc, char *argv[])
#endif
{
	std::set_terminate(CDStarGatewayApp::terminateHandler);

	signal(SIGSEGV, CDStarGatewayApp::sigHandlerFatal);
	signal(SIGILL, CDStarGatewayApp::sigHandlerFatal);
	signal(SIGFPE, CDStarGatewayApp::sigHandlerFatal);
	signal(SIGABRT, CDStarGatewayApp::sigHandlerFatal);
	signal(SIGTERM, CDStarGatewayApp::sigHandlerExit);
	signal(SIGINT, CDStarGatewayApp::sigHandlerExit);
	signal(SIGUSR1, CDStarGatewayApp::sigHandlerUSR);

	setbuf(stdout, NULL);
	if (2 != argc) {
		printf("usage: %s path_to_config_file\n", argv[0]);
		printf("       %s --version\n", argv[0]);
		return 1;
	}

	const std::string BANNER_1 = CStringUtils::string_format("%s Copyright (C) %s", CVersionInfo::getFullProductName().c_str(), CVersionInfo::getVendorName().c_str());
	const std::string BANNER_2 = CVersionInfo::getOptionalFeatures();
	const std::string BANNER_3 = "DStarGateway comes with ABSOLUTELY NO WARRANTY; see the LICENSE for details.";
	const std::string BANNER_4 = "This is free software, and you are welcome to distribute it under certain conditions that are discussed in the LICENSE file.";

	std::cout << std::endl
			<< BANNER_1 << std::endl
			<< BANNER_2 << std::endl
			<< BANNER_3 << std::endl
			<< BANNER_4 << std::endl
			<< std::endl;

	if ('-' == argv[1][0]) {
		return 0;
	}

	CDStarGatewayConfig * config = new CDStarGatewayConfig(std::string((argv[1])));
	if(!config->load()) {
		CLog::logFatal("Invalid configuration, aborting");
		return 1;
	}

	// Do not start IPv4-only handlers under an IPv6-only policy.
	TNetwork network;
	config->getNetwork(network);
	if (network.ipMode == IPM_IPV6) {
		CLog::logFatal("Gateway.ipMode=ipv6 requires IPv6 support in the gateway protocol handlers");
		delete config;
		return 1;
	}
	if (network.ipMode == IPM_DUAL)
		CLog::logInfo("Gateway.ipMode=dual: IPv6 enabled for DExtra, DPlus, DCS/XLX, G2 and DTG");

	TDaemon daemon;
	config->getDaemon(daemon);

	if (daemon.daemon) {
		CLog::logInfo("Configured as a daemon, detaching ...");
		auto res = CDaemon::daemonise(daemon.pidFile, daemon.user);

		switch (res)
		{
			case DR_PARENT:
				return 0;
			case DR_CHILD:
				break;
			case DR_PIDFILE_FAILED:
			case DR_FAILURE:
			default:
				CLog::logFatal("Failed to run as daemon");
				delete config;
				CLog::finalise();
				return 1;
		}
	}

	// Setup Log
	TLog logConf;
	config->getLog(logConf);
	CLog::finalise();
	CLog::getRepeatThreshold() = logConf.repeatThreshold;
	if(logConf.displayLevel	!= LOG_NONE && !daemon.daemon) CLog::addTarget(new CLogConsoleTarget(logConf.displayLevel));
	if(logConf.fileLevel		!= LOG_NONE) CLog::addTarget(new CLogFileTarget(logConf.fileLevel, logConf.logDir, logConf.fileRoot, logConf.fileRotate));

	//write banner in log file if we are dameon
	if(daemon.daemon) {
		CLog::logInfo(BANNER_1);
		CLog::logInfo(BANNER_2);
		CLog::logInfo(BANNER_3);
	}

	CDStarGatewayApp gateway(config);
	
	if (!gateway.init()) {
		return 1;
	}

	gateway.run();

	if(daemon.daemon) {
		CDaemon::finalise();
	}

	return 0;
}

CDStarGatewayApp::CDStarGatewayApp(CDStarGatewayConfig * config) :
m_config(config),
m_thread(NULL)
{
	assert(config != nullptr);
	g_app = this;
}

CDStarGatewayApp::~CDStarGatewayApp()
{
}

bool CDStarGatewayApp::init()
{
	return createThread();
}

void CDStarGatewayApp::run()
{
	m_thread->Run();
	m_thread->Wait();
#ifdef USE_MQTT
	if (m_mqtt)
		m_mqtt->stop();
#endif
	CLog::logInfo("exiting\n");
	CLog::finalise();
}

bool CDStarGatewayApp::createThread()
{
	CLog::logTrace("Entering CDStarGatewayApp::createThread - Thread ID %s", THREAD_ID_STR(std::this_thread::get_id()));
	// Log
	TLog log;
	m_config->getLog(log);

	// Paths
	Tpaths paths;
	m_config->getPaths(paths);
	m_thread = new CDStarGatewayThread(log.logDir, paths.dataDir, "");

	// Setup the gateway
	TGateway gatewayConfig;
	m_config->getGateway(gatewayConfig);
	TNetwork network;
	m_config->getNetwork(network);
	m_thread->setGateway(gatewayConfig.type, gatewayConfig.callsign, network.address4, network.address6, network.preferIPv6);
	m_thread->setLanguage(gatewayConfig.language);
	m_thread->setLocation(gatewayConfig.latitude, gatewayConfig.longitude);

#ifdef USE_GPSD
	// Setup GPSD
	TGPSD gpsdConfig;
	m_config->getGPSD(gpsdConfig);
#endif

	// Setup APRS
	TAPRS aprsConfig;
	m_config->getAPRS(aprsConfig);
	CAPRSHandler * outgoingAprsWriter = nullptr;
	CAPRSHandler * incomingAprsWriter = nullptr;
	if(aprsConfig.enabled && !aprsConfig.password.empty()) {
		CAPRSISHandlerThread* aprsisthread = new CAPRSISHandlerThread(gatewayConfig.callsign, aprsConfig.password,
			network.address4, network.address6, network.preferIPv6, aprsConfig.hostname, aprsConfig.port);
		outgoingAprsWriter = new CAPRSHandler(aprsisthread);

		incomingAprsWriter = new CAPRSHandler(new CDummyAPRSHandlerBackend());

		if(outgoingAprsWriter->open()) {
#ifdef USE_GPSD
			CAPRSIdFrameProvider * idFrameProvider = aprsConfig.m_positionSource == POSSRC_GPSD ? (CAPRSIdFrameProvider *)new CAPRSGPSDIdFrameProvider(gatewayConfig.callsign, gpsdConfig.m_address, gpsdConfig.m_port)
																									: new CAPRSFixedIdFrameProvider(gatewayConfig.callsign);
#else
			CAPRSIdFrameProvider * idFrameProvider = new CAPRSFixedIdFrameProvider(gatewayConfig.callsign);
#endif
			idFrameProvider->start();
			outgoingAprsWriter->setIdFrameProvider(idFrameProvider);
			m_thread->setAPRSWriters(outgoingAprsWriter, incomingAprsWriter);
		}
		else {
			delete incomingAprsWriter;
			incomingAprsWriter = nullptr;
			delete outgoingAprsWriter;
			outgoingAprsWriter = NULL;
		}
	}

	// Setup access control
	TAccessControl accessControl;
	m_config->getAccessControl(accessControl);

	CCallsignList * whiteList = new CCallsignList(accessControl.whiteList);
	if(whiteList->load() && whiteList->getCount() > 0U) {
		m_thread->setWhiteList(whiteList);
	}
	else {
		delete whiteList;
	}

	CCallsignList * blackList = new CCallsignList(accessControl.blackList);
	if(blackList->load() && blackList->getCount() > 0U) {
		m_thread->setBlackList(blackList);
	}
	else {
		delete blackList;
	}

	CCallsignList * restrictList = new CCallsignList(accessControl.restrictList);
	if(restrictList->load() && restrictList->getCount() > 0U) {
		m_thread->setRestrictList(restrictList);
	}
	else {
		delete restrictList;
	}

	// Drats
	TDRats drats;
	m_config->getDRats(drats);

	const auto versionInfo = "linux_" + CVersionInfo::getProductName() + "-" + CVersionInfo::getLongVersion();

	// Setup the repeaters
	bool ddEnabled = false;
	bool atLeastOneRepeater = false;
	CRepeaterProtocolHandlerFactory repeaterProtocolFactory;
	for(unsigned int i = 0U; i < m_config->getRepeaterCount(); i++) {
		CLog::logTrace("Adding repeaters - CDStarGatewayApp::createThread - Rpt Idx %i - Thread ID %s", i, THREAD_ID_STR(std::this_thread::get_id()));
		TRepeater rptrConfig;
		m_config->getRepeater(i, rptrConfig);
		auto  repeaterProtocolHandler = repeaterProtocolFactory.getRepeaterProtocolHandler(rptrConfig.hwType, gatewayConfig, rptrConfig.address, rptrConfig.port);
		if(repeaterProtocolHandler == nullptr)
			continue;
		atLeastOneRepeater = true;
		m_thread->addRepeater(rptrConfig.callsign,
								rptrConfig.band,
								rptrConfig.address,
								rptrConfig.port,
								rptrConfig.hwType,
								rptrConfig.reflector,
								rptrConfig.reflectorAtStartup,
								rptrConfig.reflectorReconnect,
								drats.enabled,
								rptrConfig.frequency,
								rptrConfig.offset,
								rptrConfig.range,
								rptrConfig.latitude,
								rptrConfig.longitude,
								rptrConfig.agl,
								rptrConfig.description1,
								rptrConfig.description2,
								rptrConfig.url,
								repeaterProtocolHandler,
								rptrConfig.band1,
								rptrConfig.band2,
								rptrConfig.band3);

		if (rptrConfig.dtg != 0U) {
			std::string module = rptrConfig.callsign;
			module.resize(LONG_CALLSIGN_LENGTH - 1U, ' ');
			module += rptrConfig.band;
			auto* repeater = CRepeaterHandler::findDVRepeater(module);
			TDTG dtg;
			if (repeater != nullptr && m_config->getDTG(rptrConfig.dtg, dtg))
				repeater->setDTG(dtg, gatewayConfig.type, versionInfo);
			else
				CLog::logWarning("DTG: no DV module available for %s", module.c_str());
		}

		if(outgoingAprsWriter != nullptr)
			outgoingAprsWriter->setPort(rptrConfig.callsign, rptrConfig.band, rptrConfig.frequency, rptrConfig.offset, rptrConfig.range, rptrConfig.latitude, rptrConfig.longitude, rptrConfig.agl);
		if(incomingAprsWriter != nullptr)
			incomingAprsWriter->setPort(rptrConfig.callsign, rptrConfig.band, rptrConfig.frequency, rptrConfig.offset, rptrConfig.range, rptrConfig.latitude, rptrConfig.longitude, rptrConfig.agl);

		if(!ddEnabled) ddEnabled = rptrConfig.band.length() > 1U;
	}

	CLog::logTrace("Repeaters Added - CDStarGatewayApp::createThread - Thread ID %s", THREAD_ID_STR(std::this_thread::get_id()));

	if(!atLeastOneRepeater) {
		CLog::logError("Error: no repeaters are enabled or opening network communication to repeater failed");
		return false;
	}

	m_thread->setDDModeEnabled(ddEnabled);
	CLog::logInfo("DD Mode enabled: %d", int(ddEnabled));

	// Setup ircddb
	std::vector<CIRCDDB *> clients;
	for(unsigned int i=0; i < m_config->getIrcDDBCount(); i++) {
		CLog::logTrace("Adding Ircddb - CDStarGatewayApp::createThread - Ircddb  Idx %i - Thread ID %s", i, THREAD_ID_STR(std::this_thread::get_id()));
		TircDDB ircDDBConfig;
		m_config->getIrcDDB(i, ircDDBConfig);
		CLog::logInfo("ircDDB Network %d set to %s user: %s, Quadnet %d", i + 1,ircDDBConfig.hostname.c_str(), ircDDBConfig.username.c_str(), ircDDBConfig.isQuadNet);
		CIRCDDB * ircDDB = new CIRCDDBClient(ircDDBConfig.hostname, 9007U, ircDDBConfig.username, ircDDBConfig.password, versionInfo, network.address4, network.address6, network.preferIPv6, ircDDBConfig.isQuadNet);
		clients.push_back(ircDDB);
	}
	CLog::logTrace("Added Ircddb - CDStarGatewayApp::createThread - Ircddb  Count %i - Thread ID %s", clients.size(), THREAD_ID_STR(std::this_thread::get_id()));
	if(clients.size() > 0U) {
		CIRCDDBMultiClient* multiClient = new CIRCDDBMultiClient(clients);
		multiClient->setLogIRCDDBTraffic(log.logIRCDDBTraffic);
		bool res = multiClient->open();
		if (!res) {
			CLog::logError("Cannot initialise the ircDDB protocol handler\n");
			return false;
		}
		m_thread->setIRC(multiClient);
	}

	THostsFiles hostsFilesConfig;
	m_config->getHostsFiles(hostsFilesConfig);

#ifdef USE_OPENDHT
	TDHT dhtConfig;
	m_config->getDHT(dhtConfig);
	if(dhtConfig.enabled) {
		const auto nodes = boost::algorithm::join(dhtConfig.bootstrapNodes, ",");
		CLog::logInfo("OpenDHT: configured UDP port %u, bootstrap=%s", dhtConfig.port, nodes.empty() ? "none" : nodes.c_str());
		try {
			const auto cache = hostsFilesConfig.downloadedHostFiles + "opendht-peers-" + CUtils::ToUpper(gatewayConfig.callsign) + ".txt";
			m_dhtClient = std::make_unique<CDHTClient>(dhtConfig.port, dhtConfig.bootstrapNodes,
			                                         network.address4, network.address6, cache);
			m_thread->setDHT(m_dhtClient.get());
		} catch (const std::exception& e) {
			CLog::logWarning("OpenDHT: cannot create client: %s", e.what());
		}
	}
#endif

	CLog::logTrace("Setting Up Dextra CDStarGatewayApp::createThread - Thread ID %s", THREAD_ID_STR(std::this_thread::get_id()));
	// Setup Dextra
	TDextra dextraConfig;
	m_config->getDExtra(dextraConfig);
	CLog::logInfo("DExtra enabled: %d, max. dongles: %u, url: %s", int(dextraConfig.enabled), dextraConfig.maxDongles, dextraConfig.hostfileUrl.c_str());
	m_thread->setDExtra(dextraConfig.enabled, dextraConfig.maxDongles);

	CLog::logTrace("Setting Up DCS CDStarGatewayApp::createThread - Thread ID %s", THREAD_ID_STR(std::this_thread::get_id()));
	// Setup DCS
	TDCS dcsConfig;
	m_config->getDCS(dcsConfig);
	CLog::logInfo("DCS enabled: %d, url: %s", int(dcsConfig.enabled), dcsConfig.hostfileUrl.c_str());
	m_thread->setDCS(dcsConfig.enabled);

	CLog::logTrace("Setting Up DPlus CDStarGatewayApp::createThread - Thread ID %s", THREAD_ID_STR(std::this_thread::get_id()));
	// Setup DPlus
	TDplus dplusConfig;
	m_config->getDPlus(dplusConfig);
	CLog::logInfo("D-Plus enabled: %d, max. dongles: %u, login: %s, url: %s", int(dplusConfig.enabled), dplusConfig.maxDongles, dplusConfig.login.c_str(), dplusConfig.hostfileUrl.c_str());
	m_thread->setDPlus(dplusConfig.enabled, dplusConfig.maxDongles, dplusConfig.login);

	CLog::logTrace("Setting Up XLX CDStarGatewayApp::createThread - Thread ID %s", THREAD_ID_STR(std::this_thread::get_id()));
	// Setup XLX
	TXLX xlxConfig;
	m_config->getXLX(xlxConfig);
	CLog::logInfo("XLX enabled: %d, Hosts file url: %s", int(xlxConfig.enabled), xlxConfig.hostfileUrl.c_str());
	m_thread->setXLX(xlxConfig.enabled);

	// Setup hostsfiles
	CHostsFilesManager::setHostFilesDirectories(hostsFilesConfig.downloadedHostFiles, hostsFilesConfig.customHostsFiles);
	CHostsFilesManager::setJsonHostfileUrl(hostsFilesConfig.jsonHostfileUrl);
	CHostsFilesManager::setDownloadTimeout(3600 * hostsFilesConfig.downloadTimeout);
	CHostsFilesManager::setDextra(dextraConfig.enabled, dextraConfig.hostfileUrl);
	CHostsFilesManager::setDCS   (dcsConfig.enabled,    dcsConfig.hostfileUrl);
	CHostsFilesManager::setDPlus (dplusConfig.enabled,  dplusConfig.hostfileUrl);
	CHostsFilesManager::setXLX   (xlxConfig.enabled, 	xlxConfig.hostfileUrl);

	// Setup Remote
	TRemote remoteConfig;
	m_config->getRemote(remoteConfig);
	CLog::logInfo("Remote control enabled: %d", int(remoteConfig.enabled));
	m_thread->setRemote(remoteConfig.enabled, remoteConfig.password, remoteConfig.port);

#ifdef USE_MQTT
	TMQTT mqtt{};
	m_config->getMQTT(mqtt);
	if (mqtt.enabled)
		m_mqtt = std::make_unique<CMQTTConnection>(mqtt, remoteConfig.enabled);
#endif

	// Get final things ready
	m_thread->setIcomRepeaterHandler(repeaterProtocolFactory.getIcomProtocolHandler());
	m_thread->setHBRepeaterHandler(repeaterProtocolFactory.getHBProtocolHandler());
	m_thread->setDummyRepeaterHandler(repeaterProtocolFactory.getDummyProtocolHandler());
	m_thread->setInfoEnabled(true);
	m_thread->setEchoEnabled(true);
	m_thread->setDTMFEnabled(true);
	m_thread->setLog(log.fileLevel != LOG_NONE);

#ifdef USE_MQTT
	// Start only after all gateway components have been configured successfully.
	if (m_mqtt) {
		m_thread->setMQTT(m_mqtt.get());
		if (log.mqttLevel != LOG_NONE)
			CLog::addTarget(new CLogMQTTTarget(log.mqttLevel, *m_mqtt));
		m_mqtt->start();
	}
#endif

	return true;
}

void CDStarGatewayApp::sigHandlerExit(int sig)
{
	CLog::logInfo("Caught signal : %s, shutting down gateway", strsignal(sig));

	if(g_app != nullptr && g_app->m_thread != nullptr) {
		g_app->m_thread->kill();
	}
}

void CDStarGatewayApp::sigHandlerFatal(int sig)
{
	CLog::logFatal("Caught signal : %s", strsignal(sig));
	fprintf(stderr, "Caught signal : %s\n", strsignal(sig));
#ifdef DEBUG_DSTARGW
	std::stringstream stackTrace;
	stackTrace <<  boost::stacktrace::stacktrace();
	CLog::logFatal("Stack Trace : \n%s", stackTrace.str().c_str());
	fprintf(stderr, "Stack Trace : \n%s\n", stackTrace.str().c_str());
#endif
	exit(3);
}

void CDStarGatewayApp::sigHandlerUSR(int sig)
{
	if (sig == SIGUSR1)
		CHostsFilesManager::requestUpdate();
}

void CDStarGatewayApp::terminateHandler()
{
#ifdef DEBUG_DSTARGW
	std::stringstream stackTrace;
	stackTrace <<  boost::stacktrace::stacktrace();
#endif

	std::exception_ptr eptr;
	eptr = std::current_exception(); 

	try {
        if (eptr != nullptr) {
            std::rethrow_exception(eptr);
        }
		else {
			CLog::logFatal("Unhandled unknown exception occured");
			fprintf(stderr, "Unknown ex\n");
		}
    } catch(const std::exception& e) {
        CLog::logFatal("Unhandled exception occured %s", e.what());
		fprintf(stderr, "Unhandled ex %s\n", e.what());
    }

#ifdef DEBUG_DSTARGW
	CLog::logFatal("Stack Trace : \n%s", stackTrace.str().c_str());
#endif
	exit(2);
}
