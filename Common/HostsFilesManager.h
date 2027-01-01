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

#ifndef	HostsFilesManager_H
#define	HostsFilesManager_H

#include <string>
#include <atomic>
#include <future>
#include <unordered_map>
#include "IPAddresses.h"

#include "CacheManager.h"
#include "Timer.h"
#include "DStarDefines.h"

typedef bool (*HostFileDownloadCallback)(const std::string &, const std::string &);

class CHostsFilesManager {
public: 
    static void setHostFilesDirectories(const std::string & hostFilesDir, const std::string & customHostFilesDir);
    static void setJsonHostfileUrl(const std::string& url);
    static void setDownloadCallback(HostFileDownloadCallback downloadCallback);
    static void setDextra(bool enabled, const std::string & dextraUrl);
    static void setDCS(bool enabled, const std::string & dcsUrl);
    static void setDPlus(bool enabled, const std::string & dplusUrl);
    static void setXLX(bool enabled, const std::string & xlxUrl);
    static void setCache(CCacheManager * cache);
    static void clock(unsigned int ms);
    static void setDownloadTimeout(unsigned int seconds);
    static bool UpdateHostsFromInternet();
    static bool UpdateHostsFromLocal();
    static bool UpdateHosts();
    static void requestUpdate() noexcept;
    static void requestStop() noexcept;
    static void waitForUpdate();

private:
    static std::string m_hostFilesDirectory;
    static std::string m_customFilesDirectory;

    static bool m_dextraEnabled;
    static bool m_dcsEnabled;
    static bool m_dplusEnabled;
    static bool m_xlxEnabled;

    static std::string m_dextraUrl;
    static std::string m_dcsUrl;
    static std::string m_dplusUrl;
    static std::string m_xlxUrl;
    static std::string m_jsonUrl;

    static CCacheManager * m_cache;
    static CTimer m_downloadTimer;
    static std::atomic<bool> m_updateRequested;
    static std::atomic<bool> m_stopRequested;
    static std::future<bool> m_update;

    static HostFileDownloadCallback m_downloadCallback;

    struct THost {
        CIPAddresses addresses;
        DSTAR_PROTOCOL protocol;
        bool locked;
    };
    using THosts = std::unordered_map<std::string, THost>;

    static void loadReflectors(const std::string& directory);
    static void loadTextHosts(const std::string& path, DSTAR_PROTOCOL protocol, THosts& hosts);
    static void loadJsonHosts(const std::string& path, THosts& hosts);
    static void mergeHost(THosts& hosts, std::string name, const THost& host);
};

#endif