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
#include "DCSProtocolHandler.h"
#include <gtest/gtest.h>
#include <cstdlib>
#include <fstream>
#include <memory>
#include <unistd.h>

namespace {
const CIPAddress ipv4("192.0.2.208");
const CIPAddress ipv6("2001:db8::208");

TEST(HostCache, FamilyPreferenceAndResolverOrder)
{
	CCacheManager cache;
	EXPECT_EQ(cache.findGateway("XLX208 G"), nullptr) << "An unknown gateway should return a cache miss.";
	EXPECT_FALSE(cache.updateHost("XLX208 G", {ipv6}, DP_DCS, false))
		<< "The default IPv4 policy should reject IPv6-only hosts.";
	ASSERT_TRUE(cache.updateHost("XLX208 G", {ipv6, ipv4, CIPAddress("2001:db8::2")}, DP_DCS, false))
		<< "A dual-stack result should be accepted when IPv4 is enabled.";
	std::unique_ptr<CGatewayData> gateway(cache.findGateway("XLX208 G"));
	ASSERT_NE(gateway, nullptr) << "The second lookup should find the newly added gateway.";
	EXPECT_EQ(gateway->getAddress(), ipv4) << "IPv4-only mode should skip the first AAAA record.";
	cache.setNetwork(true, true, true);
	gateway.reset(cache.findGateway("XLX208 G"));
	ASSERT_NE(gateway, nullptr) << "Changing the preference should retain the cached record.";
	EXPECT_EQ(gateway->getAddress(), ipv6) << "The first AAAA record should win over the second.";
	std::unique_ptr<CRepeaterData> g2(cache.findRepeater("XLX208 B", DP_G2));
	ASSERT_NE(g2, nullptr) << "G2 should find a dual-stack route.";
	EXPECT_EQ(g2->getAddress(), ipv6) << "G2 should honor the IPv6 preference.";
	cache.disableIPv6(DP_G2);
	g2.reset(cache.findRepeater("XLX208 B", DP_G2));
	ASSERT_NE(g2, nullptr) << "An IPv4-only G2 socket should retain a route.";
	EXPECT_EQ(g2->getAddress(), ipv4) << "G2 should fall back to the A record when its IPv6 bind fails.";
	cache.setNetwork(false, true, false);
	g2.reset(cache.findRepeater("XLX208 B", DP_G2));
	ASSERT_NE(g2, nullptr) << "An IPv6-only G2 route should be usable.";
	EXPECT_EQ(g2->getAddress(), ipv6) << "G2 should select the AAAA record when IPv4 is disabled.";
	EXPECT_FALSE(cache.updateHost("XLX208 G", {ipv4}, DP_DCS, false))
		<< "An IPv4-only update should be ignored under IPv6-only policy.";
	gateway.reset(cache.findGateway("XLX208 G"));
	ASSERT_NE(gateway, nullptr) << "The previous IPv6 record should survive an unusable update.";
	EXPECT_EQ(gateway->getAddress(), ipv6) << "IPv6-only policy should override the IPv4 preference.";
}

TEST(HostCache, SocketFallbackIsProtocolSpecific)
{
	CCacheManager cache;
	cache.setNetwork(true, true, true);
	cache.disableIPv6(DP_DCS);
	cache.updateHost("DCS001 G", {ipv4, ipv6}, DP_DCS, false);
	cache.updateHost("XRF001 G", {ipv4, ipv6}, DP_DEXTRA, false);
	std::unique_ptr<CGatewayData> dcs(cache.findGateway("DCS001 G"));
	std::unique_ptr<CGatewayData> xrf(cache.findGateway("XRF001 G"));
	ASSERT_NE(dcs, nullptr) << "DCS should retain a usable IPv4 route.";
	ASSERT_NE(xrf, nullptr) << "DExtra should retain its own address candidates.";
	EXPECT_EQ(dcs->getAddress(), ipv4) << "An IPv4-only DCS socket should force the A record.";
	EXPECT_EQ(xrf->getAddress(), ipv6) << "DCS fallback should leave DExtra on IPv6.";
	EXPECT_FALSE(cache.updateHost("DCS002 G", {ipv6}, DP_DCS, false))
		<< "DCS should reject an IPv6-only destination without an IPv6 socket.";
}

TEST(HostCache, G2NatTargetUsesTheAvailableSocket)
{
	CCacheManager cache;
	cache.setNetwork(true, true, true);
	EXPECT_EQ(cache.resolveG2("2001:db8::208"), ipv6) << "G2 should accept a numeric IPv6 prefix.";
	EXPECT_TRUE(cache.resolveG2("localhost").isLoopback()) << "A hostname in the IRC prefix should resolve locally.";
	cache.disableIPv6(DP_G2);
	EXPECT_FALSE(cache.resolveG2("2001:db8::208").isValid()) << "An IPv6-only target should be dropped after bind failure.";
	EXPECT_EQ(cache.resolveG2("localhost"), CIPAddress("127.0.0.1")) << "G2 should use the IPv4 loopback record after fallback.";
}

TEST(HostCache, ScopeAndLocksSurviveUpdates)
{
	CCacheManager cache;
	cache.setNetwork(true, true, false);
	cache.updateGateway("REF001 G", "fe80::1%1", DP_DPLUS, true, true);
	cache.updateGateway("REF001 G", "192.0.2.1", DP_DCS, false, false);
	std::unique_ptr<CRepeaterData> route(cache.findRepeater("REF001 C"));
	ASSERT_NE(route, nullptr) << "An IPv6-only record should be usable even when IPv4 is preferred.";
	EXPECT_EQ(route->getAddress(), CIPAddress("fe80::1%1")) << "The address lock should retain the IPv6 scope ID.";
	EXPECT_EQ(route->getProtocol(), DP_DPLUS) << "A locked DPlus record should reject a protocol change.";
}

TEST(HostCache, UserAndRepeaterRoutes)
{
	CCacheManager cache;
	cache.setNetwork(true, true, true);
	cache.disableIPv6(DP_DEXTRA);
	cache.updateUser("F4FXL   ", "F5ZEE  B", "F1ABC  G", "2001:db8::208", "2026-01-01", DP_DEXTRA, false, false);
	std::unique_ptr<CUserData> user(cache.findUser("F4FXL   ", DP_G2));
	ASSERT_NE(user, nullptr) << "A user should resolve through a non-standard repeater to gateway mapping.";
	EXPECT_EQ(user->getAddress(), ipv6) << "The user route should retain the IPv6 gateway address.";
	EXPECT_EQ(cache.findUser("F4FXL   "), nullptr) << "The DExtra socket restriction should apply only to DExtra.";
	cache.disableIPv6(DP_G2);
	EXPECT_EQ(cache.findUser("F4FXL   ", DP_G2), nullptr) << "An IPv6-only user route should be unavailable after a failed G2 IPv6 bind.";
	cache.updateRepeater("F5ZEE  B", "F1ABC  G", "192.0.2.208", DP_DCS, false, false);
	user.reset(cache.findUser("F4FXL   ", DP_G2));
	ASSERT_NE(user, nullptr) << "G2 should find a user after an IPv4 route becomes available.";
	EXPECT_EQ(user->getAddress(), ipv4) << "The user should follow the updated repeater gateway.";
}

TEST(HostCache, UnusableHostsDoNotReplaceAnExistingRoute)
{
	CCacheManager cache;
	cache.setNetwork(true, true, true);
	cache.updateHost("XRF001 G", {ipv4}, DP_DEXTRA, false);
	for (const char* value : {"bad", "0.0.0.0", "::", "255.255.255.255"}) {
		EXPECT_FALSE(cache.updateHost("XRF001 G", {CIPAddress(value)}, DP_DEXTRA, true))
			<< "The cache should reject unusable destination " << value;
	}
	std::unique_ptr<CGatewayData> gateway(cache.findGateway("XRF001 G"));
	ASSERT_NE(gateway, nullptr) << "Invalid updates should preserve the last valid route.";
	EXPECT_EQ(gateway->getAddress(), ipv4) << "The original IPv4 route should still be selected.";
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
		cache.setNetwork(true, true, true);
	}

	void TearDown() override
	{
		CHostsFilesManager::setCache(nullptr);
		if (!directory.empty()) {
			::unlink((directory + "/XLX_Hosts.txt").c_str());
			::rmdir(directory.c_str());
		}
	}
};

TEST_F(HostCacheFile, OnlyUsableEntriesCanLockAnAddress)
{
	cache.setNetwork(true, false, false);
	std::ofstream(directory + "/XLX_Hosts.txt") << "XLX208 2001:db8::208 L\nXLX208 192.0.2.208 L\nXLX208 192.0.2.1\n";
	CHostsFilesManager::UpdateHostsFromLocal();
	std::unique_ptr<CGatewayData> gateway(cache.findGateway("XLX208 G"));
	ASSERT_NE(gateway, nullptr) << "The disabled IPv6 family should not block the valid IPv4 entry.";
	EXPECT_EQ(gateway->getAddress(), ipv4) << "The first usable lock should prevent later overrides.";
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
	EXPECT_EQ(xlx->getAddress(), ipv6) << "The custom IPv6 entry should replace the downloaded IPv4 route.";
	EXPECT_EQ(xlx->getProtocol(), DP_DCS) << "XLX should use the DCS protocol.";
	std::unique_ptr<CGatewayData> local(cache.findGateway("XLX209 G"));
	ASSERT_NE(local, nullptr) << "The host file should resolve localhost.";
	EXPECT_TRUE(local->getAddress().isLoopback()) << "localhost should yield a loopback address.";
}

TEST_F(HostCacheFile, DualEntrySendsDcsPollOverIPv6)
{
	std::ofstream(directory + "/XLX_Hosts.txt") << "XLX208 ::1\nXLX208 127.0.0.1\n";
	CHostsFilesManager::UpdateHostsFromLocal();
	std::unique_ptr<CRepeaterData> xlx(cache.findRepeater("XLX208 A"));
	ASSERT_NE(xlx, nullptr) << "Both XLX208 entries should map to the same gateway.";
	ASSERT_EQ(xlx->getAddress(), CIPAddress("::1")) << "IPv6 preference should override file order.";
	cache.setNetwork(true, true, false);
	std::unique_ptr<CRepeaterData> other(cache.findRepeater("XLX208 A"));
	ASSERT_NE(other, nullptr) << "The IPv4 entry should remain available.";
	EXPECT_EQ(other->getAddress(), CIPAddress("127.0.0.1")) << "IPv4 preference should select the second entry.";

	CUDPReaderWriter receiver("::1", 0);
	if (!receiver.open())
		GTEST_SKIP() << "IPv6 loopback unavailable.";
	CDCSProtocolHandler sender(0, "", "::1");
	ASSERT_TRUE(sender.open()) << "The DCS sender should bind an ephemeral IPv6 port.";
	const CIPEndpoint peer(xlx->getAddress(), receiver.getPort());
	ASSERT_TRUE(sender.writePoll(CPollData("F5ZEE  B", xlx->getRepeater(), DIR_OUTGOING, peer)))
		<< "The DCS poll should use the address selected from XLX_Hosts.txt.";
	unsigned char raw[32] = {};
	CIPEndpoint source;
	ASSERT_EQ(receiver.read(raw, sizeof(raw), source), 17) << "The IPv6 receiver should get a 17-byte DCS poll.";
	EXPECT_EQ(source, CIPEndpoint(CIPAddress("::1"), sender.getPort())) << "The poll should originate from the DCS socket.";
	sender.close();
}
}
