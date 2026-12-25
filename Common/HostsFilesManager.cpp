/*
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

#include <unordered_map>

#include "HostsFilesManager.h"
#include "HostFile.h"
#include "IPAddress.h"
#include "Log.h"

std::string CHostsFilesManager::m_hostFilesDirectory("");
std::string CHostsFilesManager::m_customFilesDirectory("");

bool CHostsFilesManager::m_dextraEnabled = false;
bool CHostsFilesManager::m_dcsEnabled = false;
bool CHostsFilesManager::m_dplusEnabled = false;
bool CHostsFilesManager::m_xlxEnabled = false;

std::string CHostsFilesManager::m_dextraUrl("");
std::string CHostsFilesManager::m_dcsUrl("");
std::string CHostsFilesManager::m_dplusUrl("");
std::string CHostsFilesManager::m_xlxUrl("");

CCacheManager * CHostsFilesManager::m_cache = nullptr;
CTimer CHostsFilesManager::m_downloadTimer(1000U, 60 * 60 * 24);

HostFileDownloadCallback CHostsFilesManager::m_downloadCallback = nullptr;

void CHostsFilesManager::setHostFilesDirectories(const std::string & hostFilesDir, const std::string & customHostFilesDir)
{
    m_hostFilesDirectory.assign(hostFilesDir);
    m_customFilesDirectory.assign(customHostFilesDir);
}

void CHostsFilesManager::setDownloadCallback(HostFileDownloadCallback callback)
{
	m_downloadCallback = callback;
}

void CHostsFilesManager::setDextra(bool enabled, const std::string & url)
{
    m_dextraEnabled = enabled;
    m_dextraUrl.assign(url);
}

void CHostsFilesManager::setDPlus(bool enabled, const std::string & url)
{
    m_dplusEnabled = enabled;
    m_dplusUrl.assign(url);
}

void CHostsFilesManager::setDCS(bool enabled, const std::string & url)
{
    m_dcsEnabled = enabled;
    m_dcsUrl.assign(url);
}

void CHostsFilesManager::setXLX(bool enabled, const std::string & url)
{
    m_xlxEnabled = enabled;
    m_xlxUrl.assign(url);
}

void CHostsFilesManager::setCache(CCacheManager * cache)
{
    m_cache = cache;
}

void CHostsFilesManager::clock(unsigned int ms)
{
    m_downloadTimer.clock(ms);

    if(m_downloadTimer.hasExpired()) {
		CLog::logInfo("Downloading hosts files after %u hours", m_downloadTimer.getTimeout() / 3600U);
        UpdateHostsAsync(); // call and forget
		m_downloadTimer.start();
    }
}

void CHostsFilesManager::setDownloadTimeout(unsigned int seconds)
{
	m_downloadTimer.start(seconds);
}

static std::string hostFilePath(const std::string& directory, const std::string& fileName)
{
    if (!directory.empty() && directory.back() == '/')
        return directory + fileName;
    return directory + "/" + fileName;
}

bool CHostsFilesManager::UpdateHostsFromInternet()
{
    CLog::logInfo("Updating hosts files from internet");
    bool ret = true;
    if(m_dextraEnabled && !m_dextraUrl.empty()) ret = m_downloadCallback(m_dextraUrl, hostFilePath(m_hostFilesDirectory, DEXTRA_HOSTS_FILE_NAME)) && ret;
    if(m_dcsEnabled    && !m_dcsUrl.empty())    ret = m_downloadCallback(m_dcsUrl, hostFilePath(m_hostFilesDirectory, DCS_HOSTS_FILE_NAME)) && ret;
    if(m_dplusEnabled  && !m_dplusUrl.empty())  ret = m_downloadCallback(m_dplusUrl, hostFilePath(m_hostFilesDirectory, DPLUS_HOSTS_FILE_NAME)) && ret;
    if(m_xlxEnabled    && !m_xlxUrl.empty())    ret = m_downloadCallback(m_xlxUrl, hostFilePath(m_hostFilesDirectory, XLX_HOSTS_FILE_NAME)) && ret;

    if(!ret) CLog::logWarning("Some hosts files failed to downlaod");

    CHostsFilesManager::loadReflectors(m_hostFilesDirectory);

    return ret;
}

bool CHostsFilesManager::UpdateHostsFromLocal()
{
    CHostsFilesManager::loadReflectors(m_customFilesDirectory);
    return true;
}

bool CHostsFilesManager::UpdateHosts()
{
    bool ret = UpdateHostsFromInternet();
    UpdateHostsFromLocal() && ret;

    return ret;
}

std::future<bool> CHostsFilesManager::UpdateHostsAsync()
{
    auto fut = std::async(std::launch::async, UpdateHosts);
    return fut;
}

void CHostsFilesManager::loadReflectors(const std::string & directory)
{
    if (m_xlxEnabled) {
		std::string fileName = hostFilePath(directory, XLX_HOSTS_FILE_NAME);
		loadReflectors(fileName, DP_DCS);
	}
	
	if (m_dplusEnabled) {
		std::string fileName = hostFilePath(directory, DPLUS_HOSTS_FILE_NAME);
		loadReflectors(fileName, DP_DPLUS);
	}

	if (m_dextraEnabled) {
		std::string fileName = hostFilePath(directory, DEXTRA_HOSTS_FILE_NAME);
		loadReflectors(fileName, DP_DEXTRA);
	}

	if (m_dcsEnabled) {
		std::string fileName = hostFilePath(directory, DCS_HOSTS_FILE_NAME);
		loadReflectors(fileName, DP_DCS);
	}
}

void CHostsFilesManager::loadReflectors(const std::string & hostFileName, DSTAR_PROTOCOL proto)
{
    if(m_cache == nullptr) {
        CLog::logDebug("HostsFilesManager cache not initialized");
        return;
    }

	// Group only within one file so a custom entry replaces the downloaded list.
	unsigned int count = 0U;
	std::unordered_map<std::string, std::vector<CIPAddress>> hosts;
	CHostFile hostFile(hostFileName, false);
	for (unsigned int i = 0U; i < hostFile.getCount(); i++) {
		std::string reflector = hostFile.getName(i);
		reflector.resize(LONG_CALLSIGN_LENGTH - 1U, ' ');
		reflector += 'G';

		const auto addresses = CIPAddress::resolve(hostFile.getAddress(i));
		if (addresses.empty())
			continue;

		// A lock applies to this row alone. An unusable row must not block a valid one.
		if (hostFile.getLock(i)) {
			if (m_cache->updateHost(reflector, addresses, proto, true)) {
				CLog::logInfo("Locking %s to %s", reflector.c_str(), hostFile.getAddress(i).c_str());
				hosts.erase(reflector);
				count++;
			}
			continue;
		}

		// The last entry wins within each family, preserving DNS order.
		auto& candidates = hosts[reflector];
		candidates.insert(candidates.begin(), addresses.begin(), addresses.end());
	}

	for (const auto& entry : hosts) {
		if (m_cache->updateHost(entry.first, entry.second, proto, false))
			count++;
	}

	std::string protoString;
	switch (proto)
	{
	case DP_DEXTRA:
		protoString =  "DExtra";
		break;
	case DP_DCS:
		protoString = "DCS";
		break;
	case DP_DPLUS:
		protoString = "DPlus";
		break;
	default:
		// ???
		break;
	}

	CLog::logInfo("Loaded %u of %u %s hosts from %s", count, hostFile.getCount(), protoString.c_str() , hostFileName.c_str());
}