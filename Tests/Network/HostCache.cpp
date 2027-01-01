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

#include "CacheManager.h"
#include "HostsFilesManager.h"
#include "NetUtils.h"
#include "RepeaterHandler.h"
#include "DCSProtocolHandler.h"
#include <gtest/gtest.h>
#include <cstdlib>
#include <fstream>
#include <memory>
#include <unistd.h>
#include <sys/stat.h>

namespace {
const CIPAddress ipv4("192.0.2.208");
const CIPAddress ipv6("2001:db8::208");

TEST(HostCache, RestoreStandardGatewayFromUserOrRepeater)
{
	for (bool viaUser : {false, true}) {
		SCOPED_TRACE(viaUser);
		CCacheManager cache;
		cache.updateUser("F4FXL   ", "F5ZOW  B", "F1ABC  G", CIPAddresses("192.0.2.1"),
		                 "2026-12-25 09:00:00", DP_DEXTRA, false, false);
		cache.updateRepeater("F5ZOW  C", "F1ABC  G", CIPAddresses("192.0.2.1"), DP_DEXTRA, false, false);
		std::unique_ptr<CRepeaterData> route(cache.findRepeater("F5ZOW  B"));
		ASSERT_NE(route, nullptr);
		ASSERT_EQ(route->getGateway(), "F1ABC  G") << "A shared gateway must remain supported.";

		if (viaUser)
			cache.updateUser("F4FXL   ", "F5ZOW  B", "F5ZOW  G", CIPAddresses("2001:db8::1"),
			                 "2026-12-25 09:01:00", DP_DEXTRA, false, false);
		else
			cache.updateRepeater("F5ZOW  B", "F5ZOW  G", CIPAddresses("2001:db8::1"), DP_DEXTRA, false, false);

		route.reset(cache.findRepeater("F5ZOW  B"));
		ASSERT_NE(route, nullptr);
		EXPECT_EQ(route->getGateway(), "F5ZOW  G") << "The old exception should be removed.";
		EXPECT_EQ(route->getGatewayData().getAddress6(), CIPAddress("2001:db8::1"));
		std::unique_ptr<CUserData> user(cache.findUser("F4FXL   "));
		ASSERT_NE(user, nullptr);
		EXPECT_EQ(user->getGateway(), "F5ZOW  G") << "User routing should follow the repeater.";
		route.reset(cache.findRepeater("F5ZOW  C"));
		ASSERT_NE(route, nullptr);
		EXPECT_EQ(route->getGateway(), "F1ABC  G") << "Other modules must keep their own mapping.";
	}
}

TEST(HostCache, GatewaySnapshotKeepsBothFamilies)
{
	CCacheManager cache;
	ASSERT_TRUE(cache.updateHost("XLX208 G", {ipv6, ipv4}, DP_DCS, false));
	std::unique_ptr<CRepeaterData> route(cache.findRepeater("XLX208 B"));
	ASSERT_NE(route, nullptr);
	const auto& gateway = route->getGatewayData();
	ASSERT_TRUE(cache.updateHost("XLX208 G", {ipv4}, DP_DCS, false));
	EXPECT_EQ(gateway.getAddress4(), ipv4);
	EXPECT_EQ(gateway.getAddress6(), ipv6) << "A snapshot must survive a directory refresh.";
	for (unsigned char flags = 0; flags <= IPS_DUAL_PREFER_IPV6; ++flags) {
		EXPECT_EQ(CNetUtils::selectAddress(ipv4, ipv6, flags), CNetUtils::selectAddress({ipv6, ipv4}, flags))
			<< "A pair must follow the same policy as DNS candidates.";
	}
	EXPECT_EQ(CNetUtils::selectAddress(ipv4, CIPAddress("::"), IPS_DUAL_PREFER_IPV6), ipv4);
	EXPECT_FALSE(CNetUtils::selectAddress(ipv4, CIPAddress(), IPS_IPV6).isValid());
}

TEST(HostCache, SocketFallbackIsProtocolSpecific)
{
	CCacheManager cache;
	EXPECT_EQ(cache.findGateway("XLX208 G"), nullptr);
	ASSERT_TRUE(cache.updateHost("XLX208 G", {ipv6, ipv4}, DP_DCS, false));
	std::unique_ptr<CGatewayData> gateway(cache.findGateway("XLX208 G"));
	ASSERT_NE(gateway, nullptr);
	CRepeaterHandler::setIPSelection(DP_DCS, IPS_IPV4);
	CRepeaterHandler::setIPSelection(DP_G2, IPS_DUAL_PREFER_IPV6);
	EXPECT_EQ(CRepeaterHandler::selectAddress(*gateway, DP_DCS), ipv4);
	EXPECT_EQ(CRepeaterHandler::selectAddress(*gateway, DP_G2), ipv6);
	CRepeaterHandler::setIPSelection(DP_G2, IPS_IPV6);
	EXPECT_EQ(CRepeaterHandler::selectAddress(*gateway, DP_G2), ipv6);
	CRepeaterHandler::setIPSelection(DP_G2, IPS_IPV4);
	EXPECT_EQ(CRepeaterHandler::selectAddress(*gateway, DP_G2), ipv4);
}

TEST(HostCache, NewUDPRoutesRespectLocalIPv6Binding)
{
	CCacheManager cache;
	const CIPAddress v4("127.0.0.1"), v6("::1");
	ASSERT_TRUE(cache.updateHost("XLX208 G", {v4, v6}, DP_DCS, false));
	std::unique_ptr<CGatewayData> gateway(cache.findGateway("XLX208 G"));
	ASSERT_NE(gateway, nullptr);

	// An unscoped link-local source cannot be bound. Simulate a change of network
	// without relying on an external host, an interface name or a default route.
	for (const auto protocol : {DP_G2, DP_DEXTRA, DP_DPLUS, DP_DCS}) {
		SCOPED_TRACE(protocol);
		CRepeaterHandler::setIPSelection(protocol, IPS_DUAL_PREFER_IPV6);
		CRepeaterHandler::setLocalAddress("0.0.0.0", "fe80::1");
		EXPECT_EQ(v4, CRepeaterHandler::selectAddress(*gateway, protocol))
			<< "A failed IPv6 bind should leave IPv4 usable.";
		CRepeaterHandler::setLocalAddress("0.0.0.0", "::");
		if (CNetUtils::hasRoute(v6, CIPAddress("::"))) {
			EXPECT_EQ(v6, CRepeaterHandler::selectAddress(*gateway, protocol))
				<< "The next lookup must retry IPv6 without refreshing the cache.";
		}
		CRepeaterHandler::setIPSelection(protocol, IPS_IPV4);
	}
	CRepeaterHandler::setLocalAddress("", "");
	EXPECT_EQ(v6, gateway->getAddress6()) << "Falling back must not remove the cached IPv6 address.";
}

TEST(HostCache, ScopeAndLocksSurviveUpdates)
{
	CCacheManager cache;
	cache.updateGateway("REF001 G", CIPAddresses("fe80::1%1"), DP_DPLUS, true, true);
	cache.updateGateway("REF001 G", CIPAddresses("192.0.2.1"), DP_DCS, false, false);
	std::unique_ptr<CRepeaterData> route(cache.findRepeater("REF001 C"));
	ASSERT_NE(route, nullptr) << "An IPv6-only record should be usable even when IPv4 is preferred.";
	EXPECT_EQ(route->getGatewayData().getAddress6(), CIPAddress("fe80::1%1")) << "The address lock should retain the IPv6 scope ID.";
	EXPECT_EQ(route->getProtocol(), DP_DPLUS) << "A locked DPlus record should reject a protocol change.";
}

TEST(HostCache, UserAndRepeaterRoutes)
{
	CCacheManager cache;
	cache.updateUser("F4FXL   ", "F5ZEE  B", "F1ABC  G", CIPAddresses("2001:db8::208"), "2026-01-01", DP_DEXTRA, false, false);
	std::unique_ptr<CUserData> user(cache.findUser("F4FXL   "));
	ASSERT_NE(user, nullptr) << "A user should resolve through a non-standard repeater to gateway mapping.";
	EXPECT_EQ(user->getGatewayData().getAddress6(), ipv6) << "The user route should retain the IPv6 gateway address.";
	CRepeaterHandler::setIPSelection(DP_G2, IPS_IPV4);
	EXPECT_FALSE(CRepeaterHandler::selectAddress(user->getGatewayData(), DP_G2).isValid());
	cache.updateRepeater("F5ZEE  B", "F1ABC  G", CIPAddresses("192.0.2.208"), DP_DCS, false, false);
	user.reset(cache.findUser("F4FXL   "));
	ASSERT_NE(user, nullptr) << "G2 should find a user after an IPv4 route becomes available.";
	EXPECT_EQ(user->getGatewayData().getAddress4(), ipv4) << "The user should follow the updated repeater gateway.";
}

TEST(HostCache, UnusableHostsDoNotReplaceAnExistingRoute)
{
	CCacheManager cache;
	cache.updateHost("XRF001 G", {ipv4}, DP_DEXTRA, false);
	for (const char* value : {"bad", "0.0.0.0", "::", "255.255.255.255"}) {
		EXPECT_FALSE(cache.updateHost("XRF001 G", {CIPAddress(value)}, DP_DEXTRA, true))
			<< "The cache should reject unusable destination " << value;
	}
	std::unique_ptr<CGatewayData> gateway(cache.findGateway("XRF001 G"));
	ASSERT_NE(gateway, nullptr) << "Invalid updates should preserve the last valid route.";
	EXPECT_EQ(gateway->getAddress4(), ipv4) << "The original IPv4 route should still be selected.";
}

TEST(HostCache, FirstUsableAddressOfEachFamily)
{
	CCacheManager cache;
	ASSERT_TRUE(cache.updateHost("XLX208 G", {CIPAddress("::"), CIPAddress("0.0.0.0"), ipv6, ipv4,
		CIPAddress("192.0.2.9"), CIPAddress("2001:db8::9")}, DP_DCS, false))
		<< "Unusable addresses must not mask later A and AAAA records.";
	std::unique_ptr<CGatewayData> route(cache.findGateway("XLX208 G"));
	ASSERT_NE(route, nullptr) << "The first usable A record should be cached.";
	EXPECT_EQ(route->getAddress4(), ipv4) << "Later A records must not replace the first usable one.";
	EXPECT_EQ(route->getAddress6(), ipv6) << "Later AAAA records must not replace the first usable one.";
}

TEST(HostCache, LocalBindingReplacesBothFamilies)
{
	CCacheManager cache;
	cache.updateGateway("F4FXL  G", CIPAddresses("2001:db8::208"), DP_DEXTRA, false, false);
	cache.updateRepeater("F4FXL  B", "F4FXL  G", CIPAddresses("127.0.0.1"), DP_LOOPBACK, true, true);
	cache.updateGateway("F4FXL  G", CIPAddresses("2001:db8::9"), DP_DEXTRA, false, false);
	std::unique_ptr<CRepeaterData> route(cache.findRepeater("F4FXL  B"));
	ASSERT_NE(route, nullptr) << "A locked local route must remain usable in dual mode.";
	EXPECT_EQ(route->getProtocol(), DP_LOOPBACK) << "A directory announcement must not unlock a local route.";
	EXPECT_EQ(route->getGatewayData().getAddress4(), CIPAddress("127.0.0.1")) << "The local binding must discard any older IPv6 address.";
	EXPECT_FALSE(route->getGatewayData().getAddress6().isValid());
}

TEST(HostCache, DirectoryUpdatesRespectHostLocksAndKeepBothFamilies)
{
	for (bool lockAddress : {false, true}) {
		SCOPED_TRACE(lockAddress);
		CCacheManager cache;
		ASSERT_TRUE(cache.updateHost("REF001 G", {ipv4, ipv6}, DP_DPLUS, lockAddress))
			<< "The Hosts entry should lock the DPlus protocol.";

		auto check = [&](const CIPAddress& expected4, const CIPAddress& expected6) {
			for (bool preferIPv6 : {false, true}) {
				SCOPED_TRACE(preferIPv6);
				CRepeaterHandler::setIPSelection(DP_G2, preferIPv6 ? IPS_DUAL_PREFER_IPV6 : IPS_DUAL);
				std::unique_ptr<CRepeaterData> route(cache.findRepeater("REF001 C"));
				ASSERT_NE(route, nullptr) << "The reflector should remain routable.";
				EXPECT_EQ(route->getProtocol(), DP_DPLUS) << "Directory reports cannot override the Hosts protocol.";
				EXPECT_EQ(CRepeaterHandler::selectAddress(route->getGatewayData(), DP_G2), preferIPv6 ? expected6 : expected4)
					<< "Both families must remain available for routing.";
			}
		};

		const CIPAddress new4("192.0.2.1"), new6("2001:db8::1");
		cache.updateGateway("REF001 G", CIPAddresses(new4.toString()), DP_DEXTRA, false, false);
		check(lockAddress ? ipv4 : new4, ipv6);
		cache.updateRepeater("REF001 C", "REF001 G", CIPAddresses(new6.toString()), DP_DEXTRA, false, false);
		check(lockAddress ? ipv4 : new4, lockAddress ? ipv6 : new6);
		cache.updateUser("F4FXL   ", "REF001 C", "REF001 G", CIPAddresses(ipv4.toString()), "2026-12-24 04:00:00", DP_DEXTRA, false, false);
		check(ipv4, lockAddress ? ipv6 : new6);
	}
}

TEST(HostCache, UnlockedProtocolChangeDropsPreviousFamily)
{
	CCacheManager cache;
	cache.updateGateway("F5ZEE  G", CIPAddresses(ipv6.toString()), DP_DPLUS, false, false);
	cache.updateGateway("F5ZEE  G", CIPAddresses(ipv4.toString()), DP_DEXTRA, false, false);
	std::unique_ptr<CGatewayData> gateway(cache.findGateway("F5ZEE  G"));
	ASSERT_NE(gateway, nullptr) << "The new protocol should have a usable route.";
	EXPECT_EQ(gateway->getProtocol(), DP_DEXTRA) << "An unlocked protocol should change.";
	EXPECT_EQ(gateway->getAddress4(), ipv4) << "The previous protocol's IPv6 address must not be reused.";
	EXPECT_FALSE(gateway->getAddress6().isValid());
}

TEST(HostCache, DirectoryOrderDoesNotChooseTheFamily)
{
	for (bool firstIPv6 : {false, true}) {
		CCacheManager cache;
		cache.updateRepeater("KN4RSC A", "KN4RSC G", CIPAddresses(firstIPv6 ? "2001:db8::208" : "192.0.2.208"), DP_DEXTRA, false, false);
		cache.updateRepeater("KN4RSC A", "KN4RSC G", CIPAddresses(firstIPv6 ? "192.0.2.208" : "2001:db8::208"), DP_DEXTRA, false, false);
		for (bool preferIPv6 : {true, false}) {
			CRepeaterHandler::setIPSelection(DP_G2, preferIPv6 ? IPS_DUAL_PREFER_IPV6 : IPS_DUAL);
			std::unique_ptr<CRepeaterData> route(cache.findRepeater("KN4RSC A"));
			ASSERT_NE(route, nullptr) << "Both announcement orders should produce a G2 route.";
			EXPECT_EQ(CRepeaterHandler::selectAddress(route->getGatewayData(), DP_G2), preferIPv6 ? ipv6 : ipv4)
				<< "The lookup preference should win regardless of the last announcement.";
		}
	}
}

TEST(HostCache, RefreshOnlyTheAnnouncedFamily)
{
	CCacheManager cache;
	cache.updateGateway("KN4RSC G", CIPAddresses("192.0.2.1"), DP_DEXTRA, false, false);
	cache.updateRepeater("KN4RSC B", "KN4RSC G", CIPAddresses("2001:db8::1"), DP_DEXTRA, false, false);
	cache.updateGateway("KN4RSC G", CIPAddresses("2001:db8::208"), DP_DEXTRA, false, false);
	cache.updateGateway("KN4RSC G", CIPAddresses("192.0.2.208"), DP_DEXTRA, false, false);
	cache.updateGateway("KN4RSC G", CIPAddresses("::"), DP_DEXTRA, false, false);
	std::unique_ptr<CGatewayData> gateway(cache.findGateway("KN4RSC G"));
	ASSERT_NE(gateway, nullptr) << "Invalid input must leave the last valid addresses intact.";
	EXPECT_EQ(gateway->getAddress6(), ipv6) << "A newer IPv4 announcement must preserve the refreshed IPv6 address.";
	std::unique_ptr<CRepeaterData> route(cache.findRepeater("KN4RSC B"));
	ASSERT_NE(route, nullptr) << "G2 should still have an IPv4 candidate.";
	EXPECT_EQ(route->getGatewayData().getAddress4(), ipv4) << "The latest IPv4 address should replace the original one.";
}

TEST(HostCache, UserMovesWithoutCarryingOverGatewayAddresses)
{
	CCacheManager cache;
	cache.updateUser("F4FXL   ", "F5ZEE  B", "F5ZEE  G", CIPAddresses("2001:db8::208"), "2026-12-23 18:59:01", DP_DEXTRA, false, false);
	cache.updateUser("F4FXL   ", "F5ZEE  B", "F5ZEE  G", CIPAddresses("192.0.2.208"), "2026-12-23 18:59:01", DP_DEXTRA, false, false);
	std::unique_ptr<CUserData> user(cache.findUser("F4FXL   "));
	ASSERT_NE(user, nullptr) << "Two reports of one transmission should provide a route.";
	EXPECT_EQ(user->getGatewayData().getAddress6(), ipv6) << "Equal timestamps can still supply complementary gateway addresses.";

	cache.updateUser("F4FXL   ", "F5ZOW  B", "F5ZOW  G", CIPAddresses("192.0.2.42"), "2026-12-23 18:59:03", DP_DEXTRA, false, false);
	cache.updateUser("F4FXL   ", "F5ZEE  B", "F5ZEE  G", CIPAddresses("2001:db8::208"), "2026-12-23 18:59:02", DP_DEXTRA, false, false);
	user.reset(cache.findUser("F4FXL   "));
	ASSERT_NE(user, nullptr) << "The newer user location should be routable.";
	EXPECT_EQ(user->getRepeater(), "F5ZOW  B") << "A delayed report must not reverse the move.";
	EXPECT_EQ(user->getGateway(), "F5ZOW  G") << "The new repeater determines the gateway.";
	EXPECT_EQ(user->getGatewayData().getAddress4(), CIPAddress("192.0.2.42")) << "The old gateway's IPv6 address must stay with that gateway.";
	EXPECT_FALSE(user->getGatewayData().getAddress6().isValid());
}

TEST(HostCache, HostRefreshStillReplacesTheEntireSnapshot)
{
	CCacheManager cache;
	ASSERT_TRUE(cache.updateHost("XLX208 G", {ipv4, ipv6}, DP_DCS, false)) << "Accept both DNS results.";
	ASSERT_TRUE(cache.updateHost("XLX208 G", {ipv4}, DP_DCS, false)) << "Accept a refreshed IPv4-only host.";
	std::unique_ptr<CGatewayData> gateway(cache.findGateway("XLX208 G"));
	ASSERT_NE(gateway, nullptr) << "The refreshed record should exist.";
	EXPECT_EQ(gateway->getAddress4(), ipv4) << "A removed AAAA record must not survive a full host refresh.";
	EXPECT_FALSE(gateway->getAddress6().isValid());
}

class HostCacheFile : public ::testing::Test {
protected:
	CCacheManager cache;
	std::string directory;

	void SetUp() override
	{
		char path[] = "/tmp/dstargateway-hosts-XXXXXX";
		ASSERT_NE(::mkdtemp(path), nullptr) << "A private directory should be available for the XLX file.";
		directory = path;
		CHostsFilesManager::setHostFilesDirectories("", directory);
		CHostsFilesManager::setDextra(false, "");
		CHostsFilesManager::setDPlus(false, "");
		CHostsFilesManager::setDCS(false, "");
		CHostsFilesManager::setXLX(true, "");
		CHostsFilesManager::setCache(&cache);
	}

	void TearDown() override
	{
		CHostsFilesManager::setCache(nullptr);
		CHostsFilesManager::setJsonHostfileUrl("");
		CHostsFilesManager::setDownloadCallback(nullptr);
		if (!directory.empty()) {
			::unlink((directory + "/XLX_Hosts.txt").c_str());
			::unlink((directory + "/DStar_Hosts.json").c_str());
			::unlink((directory + "/custom/XLX_Hosts.txt").c_str());
			::unlink((directory + "/custom/DStar_Hosts.json").c_str());
			::rmdir((directory + "/custom").c_str());
			::rmdir(directory.c_str());
		}
	}
};

TEST_F(HostCacheFile, JsonOverridesOnlyItsOwnFamilies)
{
	std::ofstream(directory + "/XLX_Hosts.txt") << "XLX208 192.0.2.1\nXLX208 2001:db8::208\n";
	std::ofstream(directory + "/DStar_Hosts.json") << R"({"reflectors":[
		{"name":"XLX208","reflector_type":"DCS","ipv4":"192.0.2.208"}
	]})";
	CHostsFilesManager::UpdateHostsFromLocal();
	std::unique_ptr<CGatewayData> gateway(cache.findGateway("XLX208 G"));
	ASSERT_NE(gateway, nullptr);
	EXPECT_EQ(gateway->getAddress4(), ipv4);
	EXPECT_EQ(gateway->getAddress6(), ipv6) << "Pi-Star's IPv4 entry must preserve the TXT IPv6 address.";

	std::ofstream(directory + "/XLX_Hosts.txt") << "XLX208 192.0.2.1\n";
	CHostsFilesManager::UpdateHostsFromLocal();
	gateway.reset(cache.findGateway("XLX208 G"));
	ASSERT_NE(gateway, nullptr);
	EXPECT_FALSE(gateway->getAddress6().isValid()) << "A refresh must not merge with the previous snapshot.";
}

TEST_F(HostCacheFile, CustomPairReplacesDownloadedPair)
{
	ASSERT_EQ(::mkdir((directory + "/custom").c_str(), 0700), 0);
	CHostsFilesManager::setHostFilesDirectories(directory, directory + "/custom");
	CHostsFilesManager::setJsonHostfileUrl("https://example.org/hosts.json");
	CHostsFilesManager::setDownloadCallback([](const std::string& url, const std::string& path) {
		EXPECT_EQ(url, "https://example.org/hosts.json");
		EXPECT_EQ(path.substr(path.rfind('/') + 1U), "DStar_Hosts.json");
		std::ofstream(path) << R"({"reflectors":[
			{"name":"XLX208","reflector_type":"DCS","ipv4":"192.0.2.1","ipv6":"2001:db8::1"}
		]})";
		return true;
	});
	ASSERT_TRUE(CHostsFilesManager::UpdateHosts());
	std::unique_ptr<CGatewayData> gateway(cache.findGateway("XLX208 G"));
	ASSERT_NE(gateway, nullptr);
	EXPECT_EQ(gateway->getAddress6(), CIPAddress("2001:db8::1"));

	std::ofstream(directory + "/custom/XLX_Hosts.txt") << "XLX208 192.0.2.208\n";
	ASSERT_TRUE(CHostsFilesManager::UpdateHosts());
	gateway.reset(cache.findGateway("XLX208 G"));
	ASSERT_NE(gateway, nullptr);
	EXPECT_EQ(gateway->getAddress4(), ipv4);
	EXPECT_FALSE(gateway->getAddress6().isValid()) << "A custom IPv4 route must not use the Internet IPv6 address.";

	std::ofstream(directory + "/custom/DStar_Hosts.json") << R"({"reflectors":[
		{"name":"XLX208","reflector_type":"DCS","ipv6":"2001:db8::208"}
	]})";
	ASSERT_TRUE(CHostsFilesManager::UpdateHosts());
	gateway.reset(cache.findGateway("XLX208 G"));
	ASSERT_NE(gateway, nullptr);
	EXPECT_EQ(gateway->getAddress4(), ipv4);
	EXPECT_EQ(gateway->getAddress6(), ipv6);
}

TEST_F(HostCacheFile, JsonRespectsEnabledProtocolsAndAddressFamilies)
{
	CHostsFilesManager::setDextra(true, "");
	CHostsFilesManager::setDPlus(true, "");
	std::ofstream(directory + "/DStar_Hosts.json") << R"({"reflectors":[
		{"name":"DCS208","reflector_type":"DCS","ipv4":"192.0.2.1"},
		{"name":"XRF208","reflector_type":"XRF","ipv4":"localhost","ipv6":"192.0.2.1"},
		{"name":"REF208","reflector_type":"REF","ipv4":"::1","ipv6":"2001:db8::208"}
	]})";
	CHostsFilesManager::UpdateHostsFromLocal();
	EXPECT_EQ(cache.findGateway("DCS208 G"), nullptr) << "Enabling XLX must not enable other DCS entries.";
	std::unique_ptr<CGatewayData> xrf(cache.findGateway("XRF208 G"));
	ASSERT_NE(xrf, nullptr);
	EXPECT_EQ(xrf->getProtocol(), DP_DEXTRA);
	EXPECT_TRUE(xrf->getAddress4().isLoopback());
	EXPECT_FALSE(xrf->getAddress6().isValid());
	std::unique_ptr<CGatewayData> ref(cache.findGateway("REF208 G"));
	ASSERT_NE(ref, nullptr);
	EXPECT_EQ(ref->getProtocol(), DP_DPLUS);
	EXPECT_FALSE(ref->getAddress4().isValid());
	EXPECT_EQ(ref->getAddress6(), ipv6);
}

TEST_F(HostCacheFile, EmptyUrlReadsExistingJsonWithoutDownloading)
{
	CHostsFilesManager::setHostFilesDirectories(directory, directory + "/custom");
	CHostsFilesManager::setJsonHostfileUrl("");
	CHostsFilesManager::setDownloadCallback([](const std::string&, const std::string&) {
		ADD_FAILURE() << "An empty URL must not trigger a download.";
		return false;
	});
	std::ofstream(directory + "/DStar_Hosts.json") << R"({"reflectors":[
		{"name":"XLX208","reflector_type":"DCS","ipv6":"2001:db8::208"}
	]})";
	ASSERT_TRUE(CHostsFilesManager::UpdateHostsFromInternet());
	std::unique_ptr<CGatewayData> gateway(cache.findGateway("XLX208 G"));
	ASSERT_NE(gateway, nullptr) << "Read the JSON file maintained by Pi-Star.";
	EXPECT_EQ(gateway->getAddress6(), ipv6);

	std::ofstream(directory + "/DStar_Hosts.json") << R"({"reflectors":[
		{"name":"XLX208","reflector_type":"DCS","ipv4":"192.0.2.208"}
	]})";
	ASSERT_TRUE(CHostsFilesManager::UpdateHostsFromInternet());
	gateway.reset(cache.findGateway("XLX208 G"));
	ASSERT_NE(gateway, nullptr);
	EXPECT_EQ(gateway->getAddress4(), ipv4) << "Reload external changes even without a URL.";
	EXPECT_FALSE(gateway->getAddress6().isValid());
}

TEST_F(HostCacheFile, FailedDownloadStillReadsExistingJson)
{
	CHostsFilesManager::setHostFilesDirectories(directory, directory + "/custom");
	CHostsFilesManager::setJsonHostfileUrl("https://example.org/hosts.json");
	CHostsFilesManager::setDownloadCallback([](const std::string&, const std::string&) {
		return false;
	});
	std::ofstream(directory + "/DStar_Hosts.json") << R"({"reflectors":[
		{"name":"XLX208","reflector_type":"DCS","ipv4":"192.0.2.208"}
	]})";
	EXPECT_FALSE(CHostsFilesManager::UpdateHostsFromInternet()) << "Report the download failure.";
	std::unique_ptr<CGatewayData> gateway(cache.findGateway("XLX208 G"));
	ASSERT_NE(gateway, nullptr) << "The existing file must still populate an empty cache.";
	EXPECT_EQ(gateway->getAddress4(), ipv4);
}

TEST_F(HostCacheFile, DoNotCombineDifferentProtocols)
{
	CHostsFilesManager::setDPlus(true, "");
	std::ofstream(directory + "/XLX_Hosts.txt") << "XLX208 2001:db8::208\n";
	std::ofstream(directory + "/DStar_Hosts.json") << R"({"reflectors":[
		{"name":"XLX208","reflector_type":"REF","ipv4":"192.0.2.208"}
	]})";
	CHostsFilesManager::UpdateHostsFromLocal();
	std::unique_ptr<CGatewayData> gateway(cache.findGateway("XLX208 G"));
	ASSERT_NE(gateway, nullptr);
	EXPECT_EQ(gateway->getProtocol(), DP_DPLUS);
	EXPECT_EQ(gateway->getAddress4(), ipv4);
	EXPECT_FALSE(gateway->getAddress6().isValid()) << "The TXT address belongs to DCS.";
}

TEST_F(HostCacheFile, BadJsonDoesNotDiscardTextOrOtherRows)
{
	std::ofstream(directory + "/XLX_Hosts.txt") << "XLX208 192.0.2.208 L\n";
	std::ofstream(directory + "/DStar_Hosts.json") << "{";
	CHostsFilesManager::UpdateHostsFromLocal();
	std::unique_ptr<CGatewayData> gateway(cache.findGateway("XLX208 G"));
	ASSERT_NE(gateway, nullptr);
	EXPECT_EQ(gateway->getAddress4(), ipv4);
	std::ofstream(directory + "/DStar_Hosts.json") << R"({"reflectors":[
		null, {}, {"name":42},
		{"name":"XLX208","reflector_type":"DCS","ipv6":"2001:db8::208"},
		{"name":"XLX209","reflector_type":"DCS","ipv4":false,"locked":true},
		{"name":"XLX209","reflector_type":"DCS","ipv6":"2001:db8::208","locked":true},
		{"name":"XLX209","reflector_type":"DCS","ipv4":"192.0.2.1"}
	]})";
	CHostsFilesManager::UpdateHostsFromLocal();
	gateway.reset(cache.findGateway("XLX208 G"));
	ASSERT_NE(gateway, nullptr);
	EXPECT_FALSE(gateway->getAddress6().isValid()) << "A TXT lock also applies to JSON.";
	gateway.reset(cache.findGateway("XLX209 G"));
	ASSERT_NE(gateway, nullptr);
	EXPECT_EQ(gateway->getAddress6(), ipv6);
	EXPECT_FALSE(gateway->getAddress4().isValid());
	EXPECT_FALSE(cache.updateHost("XLX209 G", {ipv4}, DP_DCS, false)) << "A JSON lock must reach the cache.";
}

TEST_F(HostCacheFile, OnlyUsableEntriesCanLockAnAddress)
{
	std::ofstream(directory + "/XLX_Hosts.txt") << "XLX208 2001:db8::208 L\nXLX208 192.0.2.208 L\nXLX208 192.0.2.1\n";
	CHostsFilesManager::UpdateHostsFromLocal();
	std::unique_ptr<CGatewayData> gateway(cache.findGateway("XLX208 G"));
	ASSERT_NE(gateway, nullptr) << "A lock applies independently of local socket availability.";
	EXPECT_EQ(gateway->getAddress6(), ipv6) << "The first usable lock should prevent later overrides.";
	EXPECT_FALSE(cache.updateHost("XLX208 G", {CIPAddress("192.0.2.3")}, DP_DCS, true))
		<< "A second file should not replace a locked host.";
}

TEST_F(HostCacheFile, CustomEntriesAndHostname)
{
	cache.updateHost("XLX208 G", {ipv4}, DP_DCS, false);
	std::ofstream(directory + "/XLX_Hosts.txt") << "XLX208 2001:db8::208\nXLX209 localhost\n";
	CHostsFilesManager::UpdateHostsFromLocal();
	std::unique_ptr<CRepeaterData> xlx(cache.findRepeater("XLX208 A"));
	ASSERT_NE(xlx, nullptr) << "Module A should resolve via the XLX208 gateway.";
	EXPECT_EQ(xlx->getGatewayData().getAddress6(), ipv6) << "The custom IPv6 entry should replace the downloaded IPv4 route.";
	EXPECT_FALSE(xlx->getGatewayData().getAddress4().isValid());
	EXPECT_EQ(xlx->getProtocol(), DP_DCS) << "XLX should use the DCS protocol.";
	std::unique_ptr<CGatewayData> local(cache.findGateway("XLX209 G"));
	ASSERT_NE(local, nullptr) << "The host file should resolve localhost.";
	EXPECT_TRUE(local->getAddress4().isLoopback() || local->getAddress6().isLoopback()) << "localhost should yield a loopback address.";
}

TEST_F(HostCacheFile, DualEntrySendsDcsPollOverIPv6)
{
	std::ofstream(directory + "/XLX_Hosts.txt") << "XLX208 ::1\nXLX208 127.0.0.1\n";
	CHostsFilesManager::UpdateHostsFromLocal();
	std::unique_ptr<CRepeaterData> xlx(cache.findRepeater("XLX208 A"));
	ASSERT_NE(xlx, nullptr) << "Both XLX208 entries should map to the same gateway.";
	ASSERT_EQ(xlx->getGatewayData().getAddress6(), CIPAddress("::1")) << "The AAAA entry should be available.";
	std::unique_ptr<CRepeaterData> other(cache.findRepeater("XLX208 A"));
	ASSERT_NE(other, nullptr) << "The IPv4 entry should remain available.";
	EXPECT_EQ(other->getGatewayData().getAddress4(), CIPAddress("127.0.0.1")) << "The snapshot should retain the second entry.";

	CUDPReaderWriter receiver("::1", 0);
	if (!receiver.open())
		GTEST_SKIP() << "IPv6 loopback unavailable.";
	CDCSProtocolHandler sender(0, "", "::1");
	ASSERT_TRUE(sender.open()) << "The DCS sender should bind an ephemeral IPv6 port.";
	const CIPEndpoint peer(xlx->getGatewayData().getAddress6(), receiver.getPort());
	ASSERT_TRUE(sender.writePoll(CPollData("F5ZEE  B", xlx->getRepeater(), DIR_OUTGOING, peer)))
		<< "The DCS poll should use the address selected from XLX_Hosts.txt.";
	unsigned char raw[32] = {};
	CIPEndpoint source;
	ASSERT_EQ(receiver.read(raw, sizeof(raw), source), 17) << "The IPv6 receiver should get a 17-byte DCS poll.";
	EXPECT_EQ(source, CIPEndpoint(CIPAddress("::1"), sender.getPort())) << "The poll should originate from the DCS socket.";
	sender.close();
}
}
