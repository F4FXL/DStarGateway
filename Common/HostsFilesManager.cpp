/*
 *   Copyright (C) 2027 Luc Engelmann (LX1IQ)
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

#include <fstream>
#include <nlohmann/json.hpp>

#include "HostsFilesManager.h"
#include "HostResolveBatch.h"
#include <chrono>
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
std::string CHostsFilesManager::m_jsonUrl;

CCacheManager * CHostsFilesManager::m_cache = nullptr;
CTimer CHostsFilesManager::m_downloadTimer(1000U, 60 * 60 * 24);

std::atomic<bool> CHostsFilesManager::m_updateRequested{false};
std::atomic<bool> CHostsFilesManager::m_stopRequested{false};
std::future<bool> CHostsFilesManager::m_update;

HostFileDownloadCallback CHostsFilesManager::m_downloadCallback = nullptr;

void CHostsFilesManager::setHostFilesDirectories(const std::string & hostFilesDir, const std::string & customHostFilesDir)
{
    m_hostFilesDirectory.assign(hostFilesDir);
    m_customFilesDirectory.assign(customHostFilesDir);
}

void CHostsFilesManager::setJsonHostfileUrl(const std::string& url)
{
    m_jsonUrl = url;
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

void CHostsFilesManager::setDownloadTimeout(unsigned int seconds)
{
	m_downloadTimer.start(seconds);
}

void CHostsFilesManager::requestUpdate() noexcept
{
    static_assert(std::atomic<bool>::is_always_lock_free, "SIGUSR1 requires a lock-free flag");
    m_updateRequested.store(true, std::memory_order_relaxed);
}

void CHostsFilesManager::requestStop() noexcept
{
    static_assert(std::atomic<bool>::is_always_lock_free,
                  "Shutdown requires a lock-free flag");

    m_stopRequested.store(true, std::memory_order_relaxed);
}

void CHostsFilesManager::clock(unsigned int ms)
{
    if (m_stopRequested.load(std::memory_order_relaxed))
        return;

    m_downloadTimer.clock(ms);

    // Leave any SIGUSR1 request pending while the worker is busy.
    if (m_update.valid()) {
        if (m_update.wait_for(std::chrono::seconds(0)) != std::future_status::ready)
            return;
        waitForUpdate();
    }

    const bool due = m_downloadTimer.hasExpired();
    const bool requested = m_updateRequested.exchange(false, std::memory_order_relaxed);
    if (!due && !requested)
        return;

    if (due)
        m_downloadTimer.start();

    CLog::logInfo("Refreshing host files (%s)", requested ? "SIGUSR1" : "timer");
    try {
        m_update = std::async(std::launch::async, UpdateHosts);
    } catch (const std::exception& e) {
        CLog::logError("Failed to start host file refresh: %s", e.what());
    }
}

void CHostsFilesManager::waitForUpdate()
{
    if (!m_update.valid())
        return;

    try {
        m_update.get();
    } catch (const std::exception& e) {
        CLog::logError("Host file refresh failed: %s", e.what());
    } catch (...) {
        CLog::logError("Unknown exception during host file refresh");
    }
}

static std::string hostFilePath(const std::string& directory, const std::string& fileName)
{
    if (!directory.empty() && directory.back() == '/')
        return directory + fileName;
    return directory + "/" + fileName;
}

bool CHostsFilesManager::UpdateHostsFromInternet()
{

    if (m_stopRequested.load(std::memory_order_relaxed))
        return false;

    CLog::logInfo("Updating hosts files from internet");
    bool ret = true;
    if(!m_stopRequested.load(std::memory_order_relaxed) && m_dextraEnabled && !m_dextraUrl.empty()) ret = m_downloadCallback(m_dextraUrl, hostFilePath(m_hostFilesDirectory, DEXTRA_HOSTS_FILE_NAME)) && ret;
    if(!m_stopRequested.load(std::memory_order_relaxed) && m_dcsEnabled    && !m_dcsUrl.empty())    ret = m_downloadCallback(m_dcsUrl, hostFilePath(m_hostFilesDirectory, DCS_HOSTS_FILE_NAME)) && ret;
    if(!m_stopRequested.load(std::memory_order_relaxed) && m_dplusEnabled  && !m_dplusUrl.empty())  ret = m_downloadCallback(m_dplusUrl, hostFilePath(m_hostFilesDirectory, DPLUS_HOSTS_FILE_NAME)) && ret;
    if(!m_stopRequested.load(std::memory_order_relaxed) && m_xlxEnabled    && !m_xlxUrl.empty())    ret = m_downloadCallback(m_xlxUrl, hostFilePath(m_hostFilesDirectory, XLX_HOSTS_FILE_NAME)) && ret;

    if (!m_stopRequested.load(std::memory_order_relaxed) && !m_jsonUrl.empty() && (m_xlxEnabled || m_dcsEnabled || m_dextraEnabled || m_dplusEnabled))
        ret = m_downloadCallback(m_jsonUrl, hostFilePath(m_hostFilesDirectory, JSON_HOSTS_FILE_NAME)) && ret;

    if(!ret) CLog::logWarning("Some host files failed to download");

    CHostsFilesManager::loadReflectors(m_hostFilesDirectory);

    return ret;
}

bool CHostsFilesManager::UpdateHostsFromLocal()
{

    if (m_stopRequested.load(std::memory_order_relaxed))
        return false;

    CHostsFilesManager::loadReflectors(m_customFilesDirectory);
    return true;
}

bool CHostsFilesManager::UpdateHosts()
{
    bool ret = UpdateHostsFromInternet();

    if (m_stopRequested.load(std::memory_order_relaxed))
        return false;

    return UpdateHostsFromLocal() && ret;
}

void CHostsFilesManager::loadReflectors(const std::string& directory)
{
	if (m_cache == nullptr ||
            m_stopRequested.load(std::memory_order_relaxed))
		return;

	// Each directory starts fresh. A custom entry replaces the entire downloaded pair.
	THosts hosts;
	if (m_xlxEnabled)
		loadTextHosts(hostFilePath(directory, XLX_HOSTS_FILE_NAME), DP_DCS, hosts);
	if (m_dplusEnabled)
		loadTextHosts(hostFilePath(directory, DPLUS_HOSTS_FILE_NAME), DP_DPLUS, hosts);
	if (m_dextraEnabled)
		loadTextHosts(hostFilePath(directory, DEXTRA_HOSTS_FILE_NAME), DP_DEXTRA, hosts);
	if (m_dcsEnabled)
		loadTextHosts(hostFilePath(directory, DCS_HOSTS_FILE_NAME), DP_DCS, hosts);
	loadJsonHosts(hostFilePath(directory, JSON_HOSTS_FILE_NAME), hosts);

        if (m_stopRequested.load(std::memory_order_relaxed)) {
                CLog::logInfo("Hostfile refresh cancelled");
                return;
        }

	unsigned int count = 0U;
	for (const auto& entry : hosts) {
		const auto& host = entry.second;
		const auto& addresses = host.addresses;
		if (m_cache->updateHost(entry.first, {addresses.getAddress4(), addresses.getAddress6()}, host.protocol, host.locked)) {
			if (host.locked)
				CLog::logInfo("Locking %s to %s", entry.first.c_str(), addresses.toString().c_str());
			++count;
		}
	}
	CLog::logInfo("Loaded %u hosts from %s", count, directory.c_str());
}

void CHostsFilesManager::mergeHost(THosts& hosts, std::string name, const THost& host)
{
	if (host.addresses.empty())
		return;

	name.resize(LONG_CALLSIGN_LENGTH - 1U, ' ');
	name += 'G';
	auto [it, inserted] = hosts.try_emplace(name, host);
	if (inserted || it->second.locked)
		return;
	auto& current = it->second;

	// A lock covers its own row only. Never mix addresses from different protocols.
	if (host.locked || current.protocol != host.protocol) {
		current = host;
		return;
	}

	current.addresses.add(host.addresses.getAddress4());
	current.addresses.add(host.addresses.getAddress6());
}

void CHostsFilesManager::loadTextHosts(const std::string& path, DSTAR_PROTOCOL protocol, THosts& hosts)
{
        if (m_stopRequested.load(std::memory_order_relaxed))
                return;

        CHostFile file(path, false);
        const auto count = file.getCount();

        if (count == 0U)
                return;

        CLog::logInfo("Reading %u host entries from %s",
                      count, path.c_str());

        const auto started = std::chrono::steady_clock::now();

        std::vector<CIPAddresses> resolved(count);

        const bool completed = HostResolveBatch::run(
                resolved, m_stopRequested,
                [&file](std::size_t index) {
                        return CIPAddresses(
                                CIPAddress::resolve(file.getAddress(
                                        static_cast<unsigned int>(index))));
                });

        if (!completed) {
                CLog::logInfo("DNS resolution cancelled for %s", path.c_str());
                return;
        }

        unsigned int valid = 0U;

        for (unsigned int i = 0U; i < count; ++i) {
                if (!resolved[i].empty())
                        ++valid;

                mergeHost(hosts, file.getName(i),
                          {resolved[i], protocol, file.getLock(i)});
        }

        const auto elapsed =
                std::chrono::duration_cast<std::chrono::milliseconds>(
                        std::chrono::steady_clock::now() - started).count();

        CLog::logInfo("Parallel DNS: %u/%u resolved in %lld ms: %s",
                      valid, count, static_cast<long long>(elapsed),
                      path.c_str());
}

static std::string jsonString(const nlohmann::json& row, const char* key)
{
	const auto it = row.find(key);
	if (it == row.end() || !it->is_string())
		return {};

	const auto& value = it->get_ref<const std::string&>();
	if (value.find_first_of("\r\n\t") != std::string::npos || value.find('\0') != std::string::npos)
		return {};
	return value;
}

void CHostsFilesManager::loadJsonHosts(const std::string& path, THosts& hosts)
{

        if (m_stopRequested.load(std::memory_order_relaxed))
                return;

	std::ifstream file(path);
	if (!file)
		return;

	const auto document = nlohmann::json::parse(file, nullptr, false);
	const auto rows = document.find("reflectors");
	if (rows == document.end() || !rows->is_array()) {
		CLog::logWarning("Invalid JSON host file %s, expected a reflectors array", path.c_str());
		return;
	}

	CLog::logInfo("Reading %u host entries from %s", static_cast<unsigned int>(rows->size()), path.c_str());
	unsigned int invalid = 0U;

        struct PendingHost {
                std::string name;
                std::string ipv4;
                std::string ipv6;
                DSTAR_PROTOCOL protocol;
                bool locked;
        };

        std::vector<PendingHost> pending;

        const auto started = std::chrono::steady_clock::now();
	for (const auto& row : *rows) {
		const auto name = jsonString(row, "name");
		const auto type = jsonString(row, "reflector_type");
		const auto lock = row.find("locked");
		if (name.empty() || name.size() > LONG_CALLSIGN_LENGTH - 1U || name.front() == ' ' ||
		    (lock != row.end() && !lock->is_boolean())) {
			++invalid;
			continue;
		}

		DSTAR_PROTOCOL protocol;
		if (type == "DCS") {
			const bool isXLX = name.compare(0, 3, "XLX") == 0;
			if ((isXLX && !m_xlxEnabled) || (!isXLX && !m_dcsEnabled))
				continue;
			protocol = DP_DCS;
		} else if (type == "REF") {
			if (!m_dplusEnabled)
				continue;
			protocol = DP_DPLUS;
		} else if (type == "XRF") {
			if (!m_dextraEnabled)
				continue;
			protocol = DP_DEXTRA;
		} else {
			++invalid;
			continue;
		}

		pending.push_back({
                        name,
                        jsonString(row, "ipv4"),
                        jsonString(row, "ipv6"),
                        protocol,
                        lock != row.end() && lock->get<bool>()
                });
        }

        std::vector<CIPAddresses> resolved(pending.size());

        const bool completed = HostResolveBatch::run(
                resolved, m_stopRequested,
                [&pending](std::size_t i) {
                        const auto& row = pending[i];

                        const auto ipv4 = CIPAddress::resolve(
                                row.ipv4, CIPAddress::Family::IPv4);

                        if (m_stopRequested.load(std::memory_order_relaxed))
                                return CIPAddresses{};

                        const auto ipv6 = CIPAddress::resolve(
                                row.ipv6, CIPAddress::Family::IPv6);

                        CIPAddresses addresses;

                        addresses.add(CNetUtils::selectAddress(ipv4, IPS_IPV4));
                        addresses.add(CNetUtils::selectAddress(ipv6, IPS_IPV6));

                        return addresses;
                });

        if (!completed) {
                CLog::logInfo("DNS resolution cancelled for %s", path.c_str());
                return;
        }

        unsigned int valid = 0U;

        for (std::size_t i = 0U; i < pending.size(); ++i) {
                const auto& row = pending[i];

                if (resolved[i].empty()) {
                        ++invalid;
                        continue;
                }

                ++valid;

                mergeHost(hosts, row.name,
                          {resolved[i], row.protocol, row.locked});
        }

        const auto elapsed =
                std::chrono::duration_cast<std::chrono::milliseconds>(
                        std::chrono::steady_clock::now() - started).count();

        CLog::logInfo("Parallel DNS: %u/%u resolved in %lld ms: %s",
                      valid, static_cast<unsigned int>(pending.size()),
                      static_cast<long long>(elapsed), path.c_str());

        if (invalid > 0U)
		CLog::logWarning("Ignored %u invalid or unresolved entries in %s", invalid, path.c_str());
}
