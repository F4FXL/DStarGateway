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

#include <gtest/gtest.h>
#include <unistd.h>
#include <string>
#include <stdlib.h>
#include <memory>

#include "HostsFilesManager.h"
#include "CacheManager.h"
#include "DStarDefines.h"

namespace HostsFilesManagerTests
{
    class HostsFilesManager_UpdateHosts : public ::testing::Test
    {
        protected:
        std::string m_internetPath;
        std::string m_customPath;
        CCacheManager m_cache;

        HostsFilesManager_UpdateHosts() :
        m_internetPath(),
        m_customPath(),
        m_cache()
        {

        }


        void SetUp() override
        {
            char buf[2048];
            auto size = ::readlink("/proc/self/exe", buf, 2048);
            if(size > 0) {
                std::string path(buf, size);
                auto lastSlashPos = path.find_last_of('/');
                path.resize(lastSlashPos);

                m_internetPath = path + "/HostsFilesManager/internet/";
                m_customPath = path + "/HostsFilesManager/custom/";
            }

            CHostsFilesManager::setDCS(false, "");
            CHostsFilesManager::setDextra(false, "");
            CHostsFilesManager::setXLX(false, "");
            CHostsFilesManager::setDPlus(false, "");
        }

        void TearDown() override
        {
            CHostsFilesManager::setCache(nullptr);
        }

        static bool dummyDownload(const std::string & a, const std::string & b)
        {
            std::cout << a << std::endl << b;
            return true;
        }
    };

    TEST_F(HostsFilesManager_UpdateHosts, DownloadPathHasOneSeparator)
    {
        CHostsFilesManager::setDextra(true, "test");
        CHostsFilesManager::setDownloadCallback([](const std::string&, const std::string& path) {
            EXPECT_EQ("/tmp/hosts/DExtra_Hosts.txt", path);
            return true;
        });
        for (const char* directory : {"/tmp/hosts", "/tmp/hosts/"}) {
            CHostsFilesManager::setHostFilesDirectories(directory, m_customPath);
            EXPECT_TRUE(CHostsFilesManager::UpdateHostsFromInternet());
        }
        CHostsFilesManager::setDownloadCallback(nullptr);
    }

    TEST_F(HostsFilesManager_UpdateHosts, DExtraFromInternet)
    {
        CHostsFilesManager::setDextra(true, "files are actually not downloaded, we want to to check that DEXtra Hosts are stored as DExtra");
        CHostsFilesManager::setHostFilesDirectories(m_internetPath, "specify invalid custom path as we do not want to override hosts from the internet");
        CHostsFilesManager::setDownloadCallback(HostsFilesManager_UpdateHosts::dummyDownload);
        CHostsFilesManager::setCache(&m_cache);
        
        CHostsFilesManager::UpdateHosts();
        std::unique_ptr<CGatewayData> gw(m_cache.findGateway("XRF123 G"));

        ASSERT_NE(gw, nullptr) << "DExtra host not found";
        EXPECT_EQ(gw->getGateway(), "XRF123 G") << "The gateway callsign should be XRF123 G";
        EXPECT_EQ(gw->getAddress4(), CIPAddress("1.1.1.1")) << "The selected host address should be 1.1.1.1";
        EXPECT_EQ(gw->getProtocol(), DP_DEXTRA) << "The host file should select DP_DEXTRA";
    }


    TEST_F(HostsFilesManager_UpdateHosts, DExtraFromInternetCustomOverride)
    {
        CHostsFilesManager::setDextra(true, "files are actually not downloaded, we want to to check that DEXtra Hosts are stored as DExtra");
        CHostsFilesManager::setHostFilesDirectories(m_internetPath, m_customPath);
        CHostsFilesManager::setDownloadCallback(HostsFilesManager_UpdateHosts::dummyDownload);
        CHostsFilesManager::setCache(&m_cache);

        CHostsFilesManager::UpdateHosts();
        std::unique_ptr<CGatewayData> gw(m_cache.findGateway("XRF123 G"));

        ASSERT_NE(gw, nullptr) << "DExtra host not found";
        EXPECT_EQ(gw->getGateway(), "XRF123 G") << "The gateway callsign should be XRF123 G";
        EXPECT_EQ(gw->getAddress4(), CIPAddress("2.2.2.2")) << "The selected host address should be 2.2.2.2";
        EXPECT_EQ(gw->getProtocol(), DP_DEXTRA) << "The host file should select DP_DEXTRA";
    }

    TEST_F(HostsFilesManager_UpdateHosts, DCSFromInternet)
    {
        CHostsFilesManager::setDCS(true, "files are actually not downloaded, we want to to check that DEXtra Hosts are stored as DExtra");
        CHostsFilesManager::setHostFilesDirectories(m_internetPath, "specify invalid custom path as we do not want to override hosts from the internet");
        CHostsFilesManager::setDownloadCallback(HostsFilesManager_UpdateHosts::dummyDownload);
        CHostsFilesManager::setCache(&m_cache);
        
        CHostsFilesManager::UpdateHosts();
        std::unique_ptr<CGatewayData> gw(m_cache.findGateway("DCS123 G"));

        ASSERT_NE(gw, nullptr) << "DCS host not found";
        EXPECT_EQ(gw->getGateway(), "DCS123 G") << "The gateway callsign should be DCS123 G";
        EXPECT_EQ(gw->getAddress4(), CIPAddress("1.1.1.1")) << "The selected host address should be 1.1.1.1";
        EXPECT_EQ(gw->getProtocol(), DP_DCS) << "The host file should select DP_DCS";
    }


    TEST_F(HostsFilesManager_UpdateHosts, DCSFromInternetCustomOverride)
    {
        CHostsFilesManager::setDCS(true, "files are actually not downloaded, we want to to check that DEXtra Hosts are stored as DExtra");
        CHostsFilesManager::setHostFilesDirectories(m_internetPath, m_customPath);
        CHostsFilesManager::setDownloadCallback(HostsFilesManager_UpdateHosts::dummyDownload);
        CHostsFilesManager::setCache(&m_cache);

        CHostsFilesManager::UpdateHosts();
        std::unique_ptr<CGatewayData> gw(m_cache.findGateway("DCS123 G"));

        ASSERT_NE(gw, nullptr) << "DCS host not found";
        EXPECT_EQ(gw->getGateway(), "DCS123 G") << "The gateway callsign should be DCS123 G";
        EXPECT_EQ(gw->getAddress4(), CIPAddress("2.2.2.2")) << "The selected host address should be 2.2.2.2";
        EXPECT_EQ(gw->getProtocol(), DP_DCS) << "The host file should select DP_DCS";
    }

    TEST_F(HostsFilesManager_UpdateHosts, DPlusFromInternet)
    {
        CHostsFilesManager::setDPlus(true, "files are actually not downloaded, we want to to check that DEXtra Hosts are stored as DExtra");
        CHostsFilesManager::setHostFilesDirectories(m_internetPath, "specify invalid custom path as we do not want to override hosts from the internet");
        CHostsFilesManager::setDownloadCallback(HostsFilesManager_UpdateHosts::dummyDownload);
        CHostsFilesManager::setCache(&m_cache);
        
        CHostsFilesManager::UpdateHosts();
        std::unique_ptr<CGatewayData> gw(m_cache.findGateway("REF123 G"));

        ASSERT_NE(gw, nullptr) << "DPlus host not found";
        EXPECT_EQ(gw->getGateway(), "REF123 G") << "The gateway callsign should be REF123 G";
        EXPECT_EQ(gw->getAddress4(), CIPAddress("1.1.1.1")) << "The selected host address should be 1.1.1.1";
        EXPECT_EQ(gw->getProtocol(), DP_DPLUS) << "The host file should select DP_DPLUS";
    }


    TEST_F(HostsFilesManager_UpdateHosts, DPlusFromInternetCustomOverride)
    {
        CHostsFilesManager::setDPlus(true, "files are actually not downloaded, we want to to check that DEXtra Hosts are stored as DExtra");
        CHostsFilesManager::setHostFilesDirectories(m_internetPath, m_customPath);
        CHostsFilesManager::setDownloadCallback(HostsFilesManager_UpdateHosts::dummyDownload);
        CHostsFilesManager::setCache(&m_cache);

        CHostsFilesManager::UpdateHosts();
        std::unique_ptr<CGatewayData> gw(m_cache.findGateway("REF123 G"));

        ASSERT_NE(gw, nullptr) << "DPlus host not found";
        EXPECT_EQ(gw->getGateway(), "REF123 G") << "The gateway callsign should be REF123 G";
        EXPECT_EQ(gw->getAddress4(), CIPAddress("2.2.2.2")) << "The selected host address should be 2.2.2.2";
        EXPECT_EQ(gw->getProtocol(), DP_DPLUS) << "The host file should select DP_DPLUS";
    }

    TEST_F(HostsFilesManager_UpdateHosts, XLXFromInternet)
    {
        CHostsFilesManager::setXLX(true, "files are actually not downloaded, we want to to check that DEXtra Hosts are stored as DExtra");
        CHostsFilesManager::setHostFilesDirectories(m_internetPath, "specify invalid custom path as we do not want to override hosts from the internet");
        CHostsFilesManager::setDownloadCallback(HostsFilesManager_UpdateHosts::dummyDownload);
        CHostsFilesManager::setCache(&m_cache);
        
        CHostsFilesManager::UpdateHosts();
        std::unique_ptr<CGatewayData> gw(m_cache.findGateway("XLX123 G"));

        ASSERT_NE(gw, nullptr) << "XLX host not found";
        EXPECT_EQ(gw->getGateway(), "XLX123 G") << "The gateway callsign should be XLX123 G";
        EXPECT_EQ(gw->getAddress4(), CIPAddress("1.1.1.1")) << "The selected host address should be 1.1.1.1";
        EXPECT_EQ(gw->getProtocol(), DP_DCS) << "The host file should select DP_DCS";
    }


    TEST_F(HostsFilesManager_UpdateHosts, XLXFromInternetCustomOverride)
    {
        CHostsFilesManager::setXLX(true, "files are actually not downloaded, we want to to check that DEXtra Hosts are stored as DExtra");
        CHostsFilesManager::setHostFilesDirectories(m_internetPath, m_customPath);
        CHostsFilesManager::setDownloadCallback(HostsFilesManager_UpdateHosts::dummyDownload);
        CHostsFilesManager::setCache(&m_cache);

        CHostsFilesManager::UpdateHosts();
        std::unique_ptr<CGatewayData> gw(m_cache.findGateway("XLX123 G"));

        ASSERT_NE(gw, nullptr) << "XLX host not found";
        EXPECT_EQ(gw->getGateway(), "XLX123 G") << "The gateway callsign should be XLX123 G";
        EXPECT_EQ(gw->getAddress4(), CIPAddress("2.2.2.2")) << "The selected host address should be 2.2.2.2";
        EXPECT_EQ(gw->getProtocol(), DP_DCS) << "The host file should select DP_DCS";
    }
}