/*
 *   Copyright (c) 2026 by Geoffrey Merck F4FXL / KC3FRA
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
#include <gtest/gtest.h>
#include <cstdlib>
#include <fstream>
#include <string>
#include <unistd.h>

namespace {
class DTGConfig : public ::testing::Test {
protected:
	char path[64] = "/tmp/dstargateway-dtg-XXXXXX";

	void SetUp() override
	{
		int fd = mkstemp(path);
		ASSERT_GE(fd, 0) << "The test needs a temporary gateway configuration file.";
		::close(fd);
	}

	void TearDown() override { ::unlink(path); }

	void writeConfig(const std::string& settings)
	{
		std::ofstream file(path);
		file << "[Gateway]\ncallsign=F5ZEE\n[Repeater_1]\nenabled=true\ntype=hb\nband=B\n" << settings;
		file.close();
		ASSERT_TRUE(file) << "Could not write DTG settings to " << path;
	}
};

TEST_F(DTGConfig, DisabledByDefault)
{
	writeConfig("[DTG_1]\nname=Unused\n");
	CDStarGatewayConfig config(path);
	ASSERT_TRUE(config.load()) << "An inactive network needs no credentials.";
	TRepeater module{};
	config.getRepeater(0U, module);
	EXPECT_EQ(0U, module.dtg) << "Existing repeaters must remain independent of DTG.";
	TDTG network{};
	EXPECT_FALSE(config.getDTG(1U, network)) << "A section alone must not enable a network.";
}

TEST_F(DTGConfig, NetworkNumbersAndAliases)
{
	writeConfig("dtg=4\nreflector=DCS208 C\n"
	            "[Repeater 2]\nEnabled=1\nType=HB\nBand=C\nPort=20012\nDTG=2\n"
	            "[DTG_1]\nenabled=false\n"
	            "[DTG 2]\nEnabled=1\nName=Second\nAddress=2001:db8::2\nPort=30123\nPassword=Secret\n"
	            "[DTG_4]\nenabled=true\nname=Fourth\naddress=dtg.example.org\npassword=test\n");
	CDStarGatewayConfig config(path);
	ASSERT_TRUE(config.load()) << "Both section spellings and non-consecutive networks should load.";
	ASSERT_EQ(2U, config.getRepeaterCount()) << "Each module should retain its own DTG selection.";
	TRepeater module{};
	TDTG network{};
	config.getRepeater(0U, module);
	EXPECT_EQ(4U, module.dtg) << "Disabled networks must not renumber later sections.";
	EXPECT_EQ("DCS208 C", module.reflector) << "Selecting DTG should preserve the configured reflector.";
	ASSERT_TRUE(config.getDTG(module.dtg, network)) << "The first module selects DTG_4.";
	EXPECT_EQ("Fourth", network.name);
	EXPECT_EQ("dtg.example.org", network.address);
	EXPECT_EQ(30071U, network.port) << "An omitted port selects the DTG protocol default.";
	config.getRepeater(1U, module);
	ASSERT_TRUE(config.getDTG(module.dtg, network)) << "The second module selects DTG 2.";
	EXPECT_EQ("2001:db8::2", network.address);
	EXPECT_EQ(30123U, network.port);
	EXPECT_EQ("Secret", network.password) << "Password case must be preserved.";
}

TEST_F(DTGConfig, IgnoreDisabledNetworkOnSelectedModule)
{
	for (const auto* settings : {"[DTG_1]\nenabled=false\n", "[DTG 1]\nEnabled=0\n", "[DTG_1]\nname=Unused\n"}) {
		SCOPED_TRACE(settings);
		writeConfig(std::string("dtg=1\nreflector=DCS208 C\nreflectorAtStartup=true\nreflectorReconnect=10\n") +
		            settings + "[Repeater_2]\nenabled=true\ntype=hb\nband=C\nport=20012\ndtg=2\n"
		            "[DTG_2]\nenabled=true\nname=Second\naddress=dtg.example.org\npassword=test\n");
		CDStarGatewayConfig config(path);
		ASSERT_TRUE(config.load()) << "A disabled network must not prevent gateway startup.";
		ASSERT_EQ(2U, config.getRepeaterCount()) << "Both modules must remain active.";
		TRepeater module{};
		config.getRepeater(0U, module);
		EXPECT_EQ(0U, module.dtg) << "Do not create a session for the disabled network.";
		EXPECT_EQ("DCS208 C", module.reflector) << "Keep the configured reflector.";
		EXPECT_TRUE(module.reflectorAtStartup) << "Keep automatic linking at startup.";
		EXPECT_EQ(RECONNECT_10MINS, module.reflectorReconnect) << "Keep the reconnect interval.";
		config.getRepeater(1U, module);
		EXPECT_EQ(2U, module.dtg) << "The other module must keep its enabled network.";
	}
}

TEST_F(DTGConfig, RejectInvalidModuleSelection)
{
	for (const auto* selection : {"dtg=1\n", "dtg=5\n", "dtg=bad\n"}) {
		writeConfig(selection);
		CDStarGatewayConfig config(path);
		EXPECT_FALSE(config.load()) << "Reject missing sections and invalid network numbers: " << selection;
	}
}

TEST_F(DTGConfig, RequireNameAndAddress)
{
	for (const auto* fields : {"name=First\n", "address=192.0.2.1\n", "name=TooLong8\naddress=192.0.2.1\n"}) {
		writeConfig(std::string("[DTG_1]\nenabled=true\npassword=test\n") + fields);
		CDStarGatewayConfig config(path);
		EXPECT_FALSE(config.load()) << "An enabled DTG network needs an address and a 1-7 character name: " << fields;
	}
}

TEST_F(DTGConfig, RejectInvalidNetworks)
{
	const std::string settings = "[DTG_1]\nenabled=true\nname=First\naddress=192.0.2.1\n";
	for (const auto* suffix : {"", "password=test\nport=0\n", "password=test\nport=65536\n",
	                           "password=test\n[DTG 1]\nenabled=false\n",
	                           "password=test\n[DTG_3]\nenabled=true\nname=FIRST\naddress=192.0.2.3\npassword=test\n"}) {
		writeConfig(settings + suffix);
		CDStarGatewayConfig config(path);
		EXPECT_FALSE(config.load()) << "Reject missing credentials, invalid ports and duplicate networks: " << suffix;
	}
}
}
