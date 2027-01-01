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

#include "../../DStarGateway/DStarGatewayConfig.h"
#include "UDPReaderWriter.h"
#include <gtest/gtest.h>
#include <fstream>
#include <cerrno>
#include <netinet/in.h>
#include <sys/socket.h>
#include <unistd.h>

namespace {
class GatewayNetwork : public ::testing::Test {
protected:
	char path[64] = "/tmp/dstargateway-test-XXXXXX";
	TGateway gateway{};
	TNetwork network{};
	TAPRS aprs{};
	THostsFiles hosts{};
	TAccessControl access{};
	TDplus dplus{};
	TDRats drats{};
	TRemote remote{};
	std::vector<TircDDB> networks;
#ifdef USE_GPSD
	TGPSD gpsd{};
#endif
	std::vector<TRepeater> repeaters;

	void SetUp() override
	{
		int fd = mkstemp(path);
		ASSERT_GE(fd, 0) << "The temporary gateway configuration file should be created.";
		::close(fd);
	}

	void TearDown() override { ::unlink(path); }

	bool load(const std::string& settings,
	          const std::string& modules = "[Repeater_1]\nenabled=true\ntype=hb\n")
	{
		return loadConfig("[Gateway]\ncallsign=F5ZEE\n" + settings + '\n' + modules);
	}

	bool loadConfig(const std::string& contents)
	{
		std::ofstream file(path);
		file << contents;
		file.close();
		if (!file) {
			ADD_FAILURE() << "Cannot write test configuration";
			return false;
		}
		CDStarGatewayConfig config(path);
		if (!config.load())
			return false;
		config.getGateway(gateway);
		config.getNetwork(network);
		config.getAPRS(aprs);
		config.getHostsFiles(hosts);
		config.getAccessControl(access);
		config.getDPlus(dplus);
		config.getDRats(drats);
		config.getRemote(remote);
		networks.resize(config.getIrcDDBCount());
		for (unsigned int i = 0; i < networks.size(); ++i)
			config.getIrcDDB(i, networks[i]);
#ifdef USE_GPSD
		config.getGPSD(gpsd);
#endif
		repeaters.resize(config.getRepeaterCount());
		for (unsigned int i = 0; i < repeaters.size(); ++i)
			config.getRepeater(i, repeaters[i]);
		return true;
	}
};

TEST_F(GatewayNetwork, GeneralAndGatewayUseTheSameSettings)
{
	for (const std::string section : {"[Gateway]", "[General]", "[gEnErAl]"}) {
		SCOPED_TRACE(section);
		ASSERT_TRUE(loadConfig(section + "\ncallsign=F4FXL\nhbPort=20123\nipMode=dual\npreferIPv6=true\n"
		                       "[Repeater_1]\nenabled=true\ntype=hb\n"));
		EXPECT_EQ("F4FXL  G", gateway.callsign);
		EXPECT_EQ(20123U, gateway.hbPort);
		EXPECT_EQ(IPM_DUAL, network.ipMode);
		EXPECT_TRUE(network.preferIPv6);
	}
}

TEST_F(GatewayNetwork, RequireExactlyOneGatewaySection)
{
	const std::string repeater = "[Repeater_1]\nenabled=true\ntype=hb\n";
	EXPECT_FALSE(loadConfig(repeater));
	EXPECT_FALSE(loadConfig("[Gateway]\ncallsign=F5ZEE\n[General]\n" + repeater))
		<< "An empty second section is still present.";
	EXPECT_FALSE(loadConfig("[General]\ncallsign=F4FXL\n[Gateway]\ncallsign=F5ZEE\n" + repeater));
	EXPECT_FALSE(loadConfig("[General]\ncallsign=F4FXL\nipMode=invalid\n" + repeater))
		<< "Invalid settings must not fall back to another section.";
}

TEST_F(GatewayNetwork, PiStarNumberedSections)
{
	ASSERT_TRUE(loadConfig("[General]\nCallsign=F4FXL\n"
	                       "[IRCDDB 1]\nEnabled=1\nHostname=irc.example.org\n"
	                       "[Repeater 1]\nEnabled=1\nType=HB\nBand=B\nPort=20012\n"));
	ASSERT_EQ(1U, networks.size()) << "The Pi-Star ircDDB section must not be silently ignored.";
	EXPECT_EQ("irc.example.org", networks[0].hostname);
	ASSERT_EQ(1U, repeaters.size());
	EXPECT_EQ("B", repeaters[0].band);
	EXPECT_EQ(20012U, repeaters[0].port);
}

TEST_F(GatewayNetwork, NumberedAliasesAreIndependentPerIndex)
{
	ASSERT_TRUE(load("[ircddb_1]\nenabled=true\nhostname=one.example.org\n"
	                 "[IrCdDb 3]\nenabled=false\n"
	                 "[IRCDDB 4]\nenabled=true\nhostname=four.example.org\n",
	                 "[Repeater_1]\nenabled=true\ntype=hb\nband=B\n"
	                 "[rEpEaTeR 4]\nenabled=true\ntype=hb\nband=C\n"));
	ASSERT_EQ(2U, networks.size());
	EXPECT_EQ("one.example.org", networks[0].hostname);
	EXPECT_EQ("four.example.org", networks[1].hostname);
	ASSERT_EQ(2U, repeaters.size());
	EXPECT_EQ("B", repeaters[0].band);
	EXPECT_EQ("C", repeaters[1].band);
}

TEST_F(GatewayNetwork, RejectBothAliasesForTheSameIndex)
{
	EXPECT_FALSE(load("[IRCDDB 2]\n[ircddb_2]\nenabled=false\n"))
		<< "A disabled section must not hide a duplicate.";
	EXPECT_FALSE(load("", "[Repeater_1]\nenabled=true\ntype=hb\n[Repeater 1]\n"))
		<< "An empty alias still conflicts with the original section.";
}

TEST_F(GatewayNetwork, RejectConflictsBeforeLoadingAnyModules)
{
	std::ofstream file(path);
	file << "[Gateway]\ncallsign=F5ZEE\n"
	     << "[IRCDDB 1]\nenabled=true\n"
	     << "[Repeater_1]\nenabled=true\ntype=hb\n"
	     << "[Repeater_4]\n[Repeater 4]\n";
	file.close();
	ASSERT_TRUE(file);
	CDStarGatewayConfig config(path);
	EXPECT_FALSE(config.load());
	EXPECT_EQ(0U, config.getIrcDDBCount());
	EXPECT_EQ(0U, config.getRepeaterCount());
}

TEST_F(GatewayNetwork, ReadPiStarSectionAliases)
{
	ASSERT_TRUE(load("[Access Control]\nWhiteList=white.txt\nBlackList=black.txt\nRestrictList=rf.txt\n"
	                 "[Hosts Files]\ndownloadedHostsFiles=/tmp/hosts\ncustomHostsfiles=/tmp/local\n"
	                 "downloadTimer=48\njsonHostfileUrl=https://example.org/hosts.json\n"
	                 "[D-Plus]\nEnabled=0\nLogin=F4FXL\nMaxDongles=3\nhostfileUrl=https://example.org/ref.txt\n"
	                 "[d-RaTs]\nEnabled=1\n"
	                 "[Remote Commands]\nEnabled=1\nPort=4343\nPassword=test\n"));
	EXPECT_EQ("white.txt", access.whiteList);
	EXPECT_EQ("black.txt", access.blackList);
	EXPECT_EQ("rf.txt", access.restrictList);
	EXPECT_EQ("/tmp/hosts/", hosts.downloadedHostFiles);
	EXPECT_EQ("/tmp/local/", hosts.customHostsFiles);
	EXPECT_EQ(48U, hosts.downloadTimeout);
	EXPECT_EQ("https://example.org/hosts.json", hosts.jsonHostfileUrl);
	EXPECT_FALSE(dplus.enabled);
	EXPECT_EQ("F4FXL", dplus.login);
	EXPECT_EQ(3U, dplus.maxDongles);
	EXPECT_EQ("https://example.org/ref.txt", dplus.hostfileUrl);
	EXPECT_TRUE(drats.enabled);
	EXPECT_TRUE(remote.enabled);
	EXPECT_EQ(4343U, remote.port);
	EXPECT_EQ("test", remote.password);
}

TEST_F(GatewayNetwork, ReadHostFileKeysInEitherSection)
{
	for (const std::string section : {"[HostsFiles]\n", "[Hosts Files]\n"}) {
		for (const std::string key : {"ReloadTime", "ReloadTimer", "downloadTimer"}) {
			SCOPED_TRACE(section + key);
			ASSERT_TRUE(load(section + "hOsTsFiLeS=/tmp/pi-star\nCustomHostsfiles=/tmp/hostfiles.d/\n" + key + "=36\n"));
			EXPECT_EQ("/tmp/pi-star/", hosts.downloadedHostFiles);
			EXPECT_EQ("/tmp/hostfiles.d/", hosts.customHostsFiles);
			EXPECT_EQ(36U, hosts.downloadTimeout);
		}
	}
}

TEST_F(GatewayNetwork, RejectConflictingHostFileKeys)
{
	for (const std::string section : {"[HostsFiles]\n", "[Hosts Files]\n"}) {
		for (const auto* keys : {"downloadedHostsFiles=/tmp/a\nHostsFiles=/tmp/a\n",
		                         "downloadTimer=24\nReloadTime=48\n",
		                         "downloadTimer=\nReloadTimer=72\n",
		                         "reloadtime=48\nRELOADTIMER=48\n"})
			EXPECT_FALSE(load(section + keys)) << section << keys;
	}
}

TEST_F(GatewayNetwork, ValidateHostFileAliasesLikeLegacyKeys)
{
	ASSERT_TRUE(load("[Hosts Files]\nHostsFiles=\nReloadTimer=\n"));
	EXPECT_EQ("/usr/local/share/dstargateway.d/", hosts.downloadedHostFiles);
	EXPECT_EQ(72U, hosts.downloadTimeout);
	EXPECT_FALSE(load("[Hosts Files]\nReloadTime=23\n"));
	EXPECT_FALSE(load("[HostsFiles]\nReloadTimer=invalid\n"));
	EXPECT_FALSE(load("[Hosts Files]\nHostsFiles=" + std::string(2049U, 'a') + "\n"));
}

TEST_F(GatewayNetwork, KeepLegacySectionNames)
{
	ASSERT_TRUE(load("[AccessControl]\nblackList=black.txt\n[HostsFiles]\ndownloadTimer=48\n"
	                 "[DPlus]\nenabled=false\n[DRats]\nenabled=true\n[Remote]\nport=4343\n"));
	EXPECT_EQ("black.txt", access.blackList);
	EXPECT_EQ(48U, hosts.downloadTimeout);
	EXPECT_FALSE(dplus.enabled);
	EXPECT_TRUE(drats.enabled);
	EXPECT_EQ(4343U, remote.port);
}

TEST_F(GatewayNetwork, RemoteCommandsWithoutUDPPassword)
{
	ASSERT_TRUE(load("[Remote Commands]\nEnabled=1\nPort=4343\n"));
	EXPECT_EQ(4343U, remote.port);
	EXPECT_TRUE(remote.password.empty()) << "The global switch must not supply a UDP password.";
#ifdef USE_MQTT
	EXPECT_TRUE(remote.enabled) << "The default MQTT transport is available without a UDP password.";
#else
	EXPECT_FALSE(remote.enabled) << "A UDP-only build needs a password.";
#endif

	ASSERT_TRUE(load("[MQTT]\nEnabled=0\n[Remote Commands]\nEnabled=1\n"));
	EXPECT_FALSE(remote.enabled) << "Without MQTT or a UDP password no transport is available.";
}

TEST_F(GatewayNetwork, RejectConflictingSectionAliases)
{
	for (const auto* sections : {"[AccessControl]\n[Access Control]", "[HostsFiles]\n[Hosts Files]",
	                             "[DPlus]\n[D-Plus]", "[DRats]\n[D-Rats]", "[Remote]\n[Remote Commands]"})
		EXPECT_FALSE(load(sections)) << sections;
}

TEST_F(GatewayNetwork, DetectQuadNetPerHostname)
{
	ASSERT_TRUE(load("ipMode=dual\n[ircddb_1]\nenabled=true\nhostname=ircv6.openquad.net\n"
	                 "[ircddb_2]\nenabled=true\nhostname=irc.example.org\n"
	                 "[ircddb_3]\nenabled=true\nhostname=relay.OpenQuad-test.example\n"
	                 "[ircddb_4]\nenabled=true\nhostname=2001:db8::1\n"));
	ASSERT_EQ(4U, networks.size());
	EXPECT_TRUE(networks[0].isQuadNet);
	EXPECT_FALSE(networks[1].isQuadNet) << "Each network must be classified independently.";
	EXPECT_TRUE(networks[2].isQuadNet) << "Match openquad anywhere, ignoring case.";
	EXPECT_EQ("relay.OpenQuad-test.example", networks[2].hostname) << "Preserve the configured hostname.";
	EXPECT_FALSE(networks[3].isQuadNet) << "An IPv6 address alone does not identify QuadNet.";
}

TEST_F(GatewayNetwork, DetectQuadNetFromDefaultHostname)
{
	ASSERT_TRUE(load("[ircddb_1]\nenabled=true\n"));
	ASSERT_EQ(1U, networks.size());
	EXPECT_EQ("ircv4.openquad.net", networks[0].hostname);
	EXPECT_TRUE(networks[0].isQuadNet) << "Classify the effective hostname, including the default.";
}

TEST_F(GatewayNetwork, HostsDirectoriesAreIndependent)
{
	ASSERT_TRUE(load("[HostsFiles]\ndownloadedHostsFiles=/tmp/downloads\ncustomHostsfiles=/tmp/hostfiles.d\n"));
	EXPECT_EQ("/tmp/downloads/", hosts.downloadedHostFiles) << "The custom path must not add another slash here.";
	EXPECT_EQ("/tmp/hostfiles.d/", hosts.customHostsFiles) << "An explicit legacy path must be preserved.";
	ASSERT_TRUE(load("[HostsFiles]\ndownloadedHostsFiles=/\ncustomHostsfiles=/tmp/custom/\n"));
	EXPECT_EQ("/", hosts.downloadedHostFiles);
	EXPECT_EQ("/tmp/custom/", hosts.customHostsFiles);
}

TEST_F(GatewayNetwork, EmptyHostsSettingsUseExistingDefaults)
{
	ASSERT_TRUE(load("[HostsFiles]\ndownloadedHostsFiles=\ncustomHostsfiles=\n"));
	EXPECT_EQ("/usr/local/share/dstargateway.d/", hosts.downloadedHostFiles);
	EXPECT_EQ("/usr/local/share/dstargateway.d/hostsfiles.d/", hosts.customHostsFiles);
	EXPECT_EQ(72U, hosts.downloadTimeout);
}

TEST_F(GatewayNetwork, JsonHostfileUrlIsOptional)
{
	ASSERT_TRUE(load("[HostsFiles]\ndownloadTimer=24\n"));
	EXPECT_TRUE(hosts.jsonHostfileUrl.empty()) << "Existing configurations must not enable JSON downloads.";
	ASSERT_TRUE(load("[HostsFiles]\njsonHostfileUrl=https://example.org/hosts.json\n"));
	EXPECT_EQ("https://example.org/hosts.json", hosts.jsonHostfileUrl);
	ASSERT_TRUE(load("[HostsFiles]\njsonHostfileUrl=\n"));
	EXPECT_TRUE(hosts.jsonHostfileUrl.empty()) << "An empty URL disables JSON downloads.";
}

TEST_F(GatewayNetwork, RejectOversizedJsonHostfileUrl)
{
	std::string url = "https://example.org/";
	url.resize(1024U, 'a');
	ASSERT_TRUE(load("[HostsFiles]\njsonHostfileUrl=" + url + "\n"));
	EXPECT_EQ(url, hosts.jsonHostfileUrl);
	EXPECT_FALSE(load("[HostsFiles]\njsonHostfileUrl=" + url + "a\ndownloadTimer=24\n"));
}

TEST_F(GatewayNetwork, InvalidHostsPathsFailEvenWithValidTimer)
{
	const std::string longPath(2049U, 'x');
	EXPECT_FALSE(load("[HostsFiles]\ndownloadedHostsFiles=" + longPath + "\ndownloadTimer=24\n"));
	EXPECT_FALSE(load("[HostsFiles]\ncustomHostsfiles=" + longPath + "\ndownloadTimer=24\n"));
}

TEST_F(GatewayNetwork, APRSUsesGatewayNetworkSettings)
{
	ASSERT_TRUE(load("ipMode=dual\npreferIPv6=true\n[APRS]\nenabled=true\npassword=12345\n"
	                 "hostname=2001:db8:1234:5678::145\nport=14580\n"
	                 "[GPSD]\naddress=2001:db8:1234:5678::2947\n"))
		<< "The gateway should accept unbracketed IPv6 addresses for APRS-IS and GPSD.";
	EXPECT_TRUE(aprs.enabled) << "An enabled APRS backend with a passcode should be active.";
	EXPECT_EQ(aprs.hostname, "2001:db8:1234:5678::145") << "The entire APRS-IS IPv6 address should reach the backend.";
	EXPECT_EQ(aprs.port, 14580U) << "The port should be read separately from the IPv6 address.";
	EXPECT_TRUE(network.preferIPv6) << "The gateway preference should remain enabled for TCP.";
#ifdef USE_GPSD
	EXPECT_EQ(gpsd.m_address, "2001:db8:1234:5678::2947") << "GPSD addresses longer than 15 characters should be preserved.";
#endif
}

TEST_F(GatewayNetwork, RepeaterIPv4Defaults)
{
	ASSERT_TRUE(load("hbAddress=\nicomAddress=",
		"[Repeater_1]\nenabled=true\ntype=hb\naddress=\n"
		"[Repeater_2]\nenabled=true\ntype=icom\n"))
		<< "Empty controller addresses should load with IPv4 defaults.";
	ASSERT_EQ(repeaters.size(), 2U) << "Both enabled repeater sections should be loaded.";
	EXPECT_EQ(gateway.hbAddress, "127.0.0.1") << "Homebrew should default to 127.0.0.1.";
	EXPECT_EQ(gateway.icomAddress, "127.0.0.1") << "Icom should default to 127.0.0.1.";
	EXPECT_EQ(repeaters[0].address, "127.0.0.1") << "An empty Homebrew destination should use IPv4 loopback.";
	EXPECT_EQ(repeaters[1].address, "127.0.0.1") << "An omitted Icom destination should use IPv4 loopback.";
}

TEST_F(GatewayNetwork, LocalIPv6DefaultsAreIndependentOfGatewayMode)
{
	ASSERT_TRUE(load("ipMode=ipv4\nhbAddress=::1\nicomAddress=::",
		"[Repeater_1]\nenabled=true\ntype=hb\n"
		"[Repeater_2]\nenabled=true\ntype=icom\naddress=\n"))
		<< "Local IPv6 controllers should be allowed in IPv4 gateway mode.";
	ASSERT_EQ(repeaters.size(), 2U) << "Both IPv6 repeaters should be loaded.";
	EXPECT_EQ(repeaters[0].address, "::1") << "Homebrew should default to ::1 when bound to IPv6.";
	EXPECT_EQ(repeaters[1].address, "::1") << "An Icom wildcard bind of :: should default the destination to ::1.";
}

TEST_F(GatewayNetwork, LongIPv6LiteralsForBothControllers)
{
	const std::string local = "2001:0db8:0123:4567:89ab:cdef:0123:4567";
	const std::string peer = "2001:0db8:0123:4567:89ab:cdef:0123:4568";
	for (const std::string type : {"hb", "icom"}) {
		ASSERT_TRUE(load(type + "Address=" + local,
			"[Repeater_1]\nenabled=true\ntype=" + type + "\naddress=" + peer))
			<< "Full-length IPv6 addresses should load for " << type;
		ASSERT_EQ(repeaters.size(), 1U) << "Exactly one module should be enabled for " << type;
		EXPECT_EQ(type == "hb" ? gateway.hbAddress : gateway.icomAddress, local)
			<< "The full controller address should be preserved for " << type;
		EXPECT_EQ(repeaters.front().address, peer)
			<< "The full destination address should be preserved for " << type;
	}
}

TEST_F(GatewayNetwork, DifferentControllersCanUseDifferentFamilies)
{
	ASSERT_TRUE(load("ipMode=dual\nhbAddress=::1\nicomAddress=172.16.0.20",
		"[Repeater_1]\nenabled=true\ntype=hb\naddress=::1\n"
		"[Repeater_2]\nenabled=true\ntype=icom\naddress=172.16.0.21\n"))
		<< "Homebrew and Icom should be able to use different address families.";
	ASSERT_EQ(repeaters.size(), 2U) << "Both independent controllers should have an enabled module.";
	EXPECT_EQ(repeaters[0].address, "::1") << "Homebrew should keep its IPv6 destination.";
	EXPECT_EQ(repeaters[1].address, "172.16.0.21") << "Icom should keep its IPv4 destination.";
}

TEST_F(GatewayNetwork, RejectMismatchedRepeaterFamilies)
{
	for (const std::string type : {"hb", "icom"}) {
		const std::string module = "[Repeater_1]\nenabled=true\ntype=" + type + "\naddress=";
		EXPECT_FALSE(load(type + "Address=::1", module + "127.0.0.1"))
			<< "An IPv6 controller should reject an IPv4 destination for " << type;
		EXPECT_FALSE(load(type + "Address=127.0.0.1", module + "::1"))
			<< "An IPv4 controller should reject an IPv6 destination for " << type;
	}
}

TEST_F(GatewayNetwork, RejectInvalidControllerAndDestinationLiterals)
{
	for (const std::string type : {"hb", "icom"}) {
		const std::string module = "[Repeater_1]\nenabled=true\ntype=" + type + "\naddress=";
		EXPECT_FALSE(load(type + "Address=2001:::1", module + "127.0.0.1"))
			<< "The malformed IPv6 controller address should be rejected for " << type;
		EXPECT_FALSE(load("", module + "192.0.2.999")) << "An IPv4 octet above 255 should be rejected for " << type;
		EXPECT_FALSE(load("", module + "[::1]"))
			<< "A destination should use an unbracketed IPv6 literal for " << type;
	}
}

TEST_F(GatewayNetwork, CheckEveryEnabledModuleSharingASocket)
{
	const std::string modules = "[Repeater_1]\nenabled=true\ntype=hb\nband=B\naddress=::1\n"
	                            "[Repeater_2]\ntype=hb\nband=C\naddress=127.0.0.1\nenabled=";
	EXPECT_FALSE(load("hbAddress=::1", modules + "true"))
		<< "The second enabled Homebrew module should fail the shared socket family check.";
	ASSERT_TRUE(load("hbAddress=::1", modules + "false"))
		<< "A disabled module should not trigger the address family check.";
	EXPECT_EQ(repeaters.size(), 1U) << "Only the enabled Homebrew module should be loaded.";
}

TEST_F(GatewayNetwork, DefaultsToDualStackWithIPv6Preference)
{
	for (const std::string section : {"[Gateway]", "[General]"}) {
		for (const std::string type : {"repeater", "hotspot"}) {
			SCOPED_TRACE(section + " " + type);
			ASSERT_TRUE(loadConfig(section + "\ncallsign=F5ZEE\ntype=" + type + "\n[Repeater_1]\nenabled=true\ntype=hb\n"))
				<< "Both gateway types should load without network settings.";
			EXPECT_EQ(network.ipMode, IPM_DUAL) << "Both families should be enabled by default.";
			EXPECT_EQ(network.address4, "0.0.0.0") << "IPv4 should listen on all interfaces.";
			EXPECT_EQ(network.address6, "::") << "IPv6 should listen on all interfaces.";
			EXPECT_TRUE(network.preferIPv6) << "Prefer IPv6 when both families are available.";
			EXPECT_EQ(gateway.hbAddress, "127.0.0.1") << "Homebrew should keep its IPv4 loopback binding.";
		}
	}
}

TEST_F(GatewayNetwork, NetworkDefaultsAreIndependent)
{
	ASSERT_TRUE(load("ipMode=ipv4")) << "An explicit IPv4-only mode should load.";
	EXPECT_EQ(network.ipMode, IPM_IPV4) << "The mode must override the dual-stack default.";
	EXPECT_TRUE(network.address6.empty()) << "The default preference must not enable IPv6.";
	EXPECT_TRUE(network.preferIPv6) << "The preference has its own default regardless of mode.";

	ASSERT_TRUE(load("preferIPv6=false")) << "An IPv4 preference should load without an explicit mode.";
	EXPECT_EQ(network.ipMode, IPM_DUAL) << "Preferring IPv4 must keep dual stack enabled.";
	EXPECT_FALSE(network.preferIPv6) << "An explicit IPv4 preference must take precedence.";

	ASSERT_TRUE(load("ipMode=ipv4\npreferIPv6=false")) << "Existing explicit settings should still load.";
	EXPECT_EQ(network.ipMode, IPM_IPV4) << "Keep the previous example's IPv4-only mode.";
	EXPECT_FALSE(network.preferIPv6) << "Keep the previous example's IPv4 preference.";
}

TEST_F(GatewayNetwork, EmptyAddress4PreservesLegacyBind)
{
	ASSERT_TRUE(load("address=127.0.0.1\naddress4="))
		<< "An empty address4 should allow the legacy address setting.";
	EXPECT_EQ(network.address4, "127.0.0.1") << "The legacy loopback bind should survive an empty address4.";
}

TEST_F(GatewayNetwork, ExplicitAddress4Wins)
{
	ASSERT_TRUE(load("address=0.0.0.0\naddress4=192.0.2.1"))
		<< "A valid address4 should override the legacy address.";
	EXPECT_EQ(network.address4, "192.0.2.1") << "The explicit address4 value should take precedence.";
}

TEST_F(GatewayNetwork, FullLengthIPv6)
{
	ASSERT_TRUE(load("ipMode=IPv6\naddress6=2001:0db8:0123:4567:89ab:cdef:0123:4567"))
		<< "Mixed-case IPv6 mode and a full-length address should be accepted.";
	EXPECT_EQ(network.ipMode, IPM_IPV6) << "IPv6 mode should be case-insensitive.";
	EXPECT_TRUE(network.address4.empty()) << "IPv6-only mode should disable the IPv4 bind.";
	EXPECT_EQ(network.address6, "2001:0db8:0123:4567:89ab:cdef:0123:4567")
		<< "The full IPv6 literal should be preserved without truncation.";
}

TEST_F(GatewayNetwork, RejectsInvalidConfiguration)
{
	for (auto setting : {"ipMode=both", "address4=::1", "address6=192.0.2.2",
	                     "address=bad", "preferIPv6=maybe", "address6=[::1]"}) {
		SCOPED_TRACE(setting);
		EXPECT_FALSE(load(setting)) << "The configuration should reject the invalid setting " << setting;
	}
}

TEST_F(GatewayNetwork, DualDefaults)
{
	ASSERT_TRUE(load("ipMode=dual")) << "Dual mode should load without explicit bind addresses.";
	EXPECT_EQ(network.address4, "0.0.0.0") << "Dual mode should listen on all IPv4 interfaces by default.";
	EXPECT_EQ(network.address6, "::") << "Dual mode should listen on all IPv6 interfaces by default.";
}

TEST_F(GatewayNetwork, InvalidBindingsDoNotFallBackToWildcard)
{
	EXPECT_FALSE(CUDPReaderWriter("", "", 0).open())
		<< "Two empty bind fields should not enable a wildcard socket.";
	EXPECT_FALSE(CUDPReaderWriter("::1", "", 0).open()) << "An IPv6 literal should be rejected in the IPv4 field.";
	EXPECT_FALSE(CUDPReaderWriter("", "127.0.0.1", 0).open())
		<< "An IPv4 literal should be rejected in the IPv6 field.";
	EXPECT_FALSE(CUDPReaderWriter("127.0.0.1", "invalid", 0).open())
		<< "A malformed IPv6 bind should fail even with a valid IPv4 address.";
}

TEST_F(GatewayNetwork, IPv4Only)
{
	ASSERT_TRUE(load("ipMode=ipv4\naddress4=127.0.0.1")) << "IPv4-only configuration should accept 127.0.0.1.";
	CUDPReaderWriter socket(network.address4, network.address6, 0);
	ASSERT_TRUE(socket.open()) << "The configured IPv4 socket should open.";
	unsigned char data = 1;
	ASSERT_TRUE(socket.write(&data, 1, CIPEndpoint(CIPAddress(network.address4), socket.getPort())))
		<< "An IPv4-only socket should send to IPv4 loopback.";
	EXPECT_FALSE(socket.write(&data, 1, CIPEndpoint(CIPAddress("::1"), socket.getPort())))
		<< "An IPv4-only socket should reject an IPv6 destination.";
}

class GatewayNetworkIPv6 : public GatewayNetwork {
	void SetUp() override
	{
		GatewayNetwork::SetUp();
		if (HasFatalFailure())
			return;
		// Probe the OS independently from the socket implementation under test.
		int fd = ::socket(AF_INET6, SOCK_DGRAM, 0);
		if (fd < 0 && (errno == EAFNOSUPPORT || errno == EPROTONOSUPPORT))
			GTEST_SKIP() << "IPv6 unavailable";
		ASSERT_GE(fd, 0) << "The OS should create an IPv6 UDP probe socket.";
		sockaddr_in6 local{};
		local.sin6_family = AF_INET6;
		local.sin6_addr = in6addr_loopback;
		int result = ::bind(fd, reinterpret_cast<sockaddr*>(&local), sizeof(local));
		int error = errno;
		::close(fd);
		if (result < 0 && error == EADDRNOTAVAIL)
			GTEST_SKIP() << "IPv6 loopback unavailable";
		ASSERT_EQ(result, 0) << "The OS should bind the probe to ::1.";
	}
};

TEST_F(GatewayNetworkIPv6, IPv6Only)
{
	ASSERT_TRUE(load("ipMode=ipv6\naddress6=::1")) << "IPv6-only configuration should accept ::1.";
	CUDPReaderWriter socket(network.address4, network.address6, 0);
	ASSERT_TRUE(socket.open()) << "The configured IPv6 socket should open.";
	unsigned char data = 2;
	ASSERT_TRUE(socket.write(&data, 1, CIPEndpoint(CIPAddress(network.address6), socket.getPort())))
		<< "An IPv6-only socket should send to IPv6 loopback.";
	EXPECT_FALSE(socket.write(&data, 1, CIPEndpoint(CIPAddress("127.0.0.1"), socket.getPort())))
		<< "An IPv6-only socket should reject an IPv4 destination.";
}

TEST_F(GatewayNetworkIPv6, DualStackSamePort)
{
	ASSERT_TRUE(load("ipMode=DUAL\naddress4=127.0.0.1\naddress6=::1\npreferIPv6=true"))
		<< "Dual mode should accept both loopback addresses and an IPv6 preference.";
	EXPECT_EQ(network.ipMode, IPM_DUAL) << "Uppercase DUAL should select both families.";
	EXPECT_TRUE(network.preferIPv6) << "The explicit IPv6 preference should be enabled.";
	CUDPReaderWriter socket(network.address4, network.address6, 0);
	ASSERT_TRUE(socket.open()) << "Both configured sockets should open on a shared port.";
	for (const auto& address : {network.address4, network.address6}) {
		CIPEndpoint destination(CIPAddress(address), socket.getPort()), sender;
		unsigned char data = 3;
		ASSERT_TRUE(socket.write(&data, 1, destination))
			<< "The dual-stack socket should send a byte to " << address;
		int size = 0;
		for (int i = 0; i < 500 && size == 0; ++i) {
			size = socket.read(&data, 1, sender);
			if (size == 0)
				usleep(1000);
		}
		ASSERT_EQ(size, 1) << "A one-byte datagram should arrive on " << address;
		EXPECT_EQ(sender, destination)
			<< "The sender should match the shared port and loopback address " << address;
	}
}
}
