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
#include <gtest/gtest.h>
#include <cstdlib>
#include <fstream>
#include <unistd.h>

namespace {
class GatewayMQTTConfig : public ::testing::Test {
protected:
	char path[64] = "/tmp/dstargateway-mqtt-XXXXXX";
	TLog logging{};
	TRemote remote{};
#ifdef USE_MQTT
	TMQTT mqtt{};
#endif

	void SetUp() override
	{
		int fd = mkstemp(path);
		ASSERT_GE(fd, 0) << "The test needs a temporary gateway configuration file.";
		::close(fd);
	}

	void TearDown() override { ::unlink(path); }

	bool load(const std::string& settings)
	{
		std::ofstream file(path);
		file << "[Gateway]\ncallsign=F5ZEE\n[Repeater_1]\nenabled=true\ntype=hb\n" << settings;
		file.close();
		if (!file) {
			ADD_FAILURE() << "Could not write the MQTT settings to " << path;
			return false;
		}

		CDStarGatewayConfig config(path);
		if (!config.load())
			return false;
		config.getLog(logging);
		config.getRemote(remote);
#ifdef USE_MQTT
		config.getMQTT(mqtt);
#endif
		return true;
	}
};

#ifdef USE_MQTT
TEST_F(GatewayMQTTConfig, RequireExplicitDeactivation)
{
	ASSERT_TRUE(load("[Log]\nfileLevel=debug\n")) << "Existing configurations should work without an MQTT section.";
	EXPECT_TRUE(mqtt.enabled) << "An absent MQTT section should enable the client.";
	EXPECT_EQ(LOG_NONE, logging.mqttLevel) << "The default configuration should publish no logs to MQTT.";

	ASSERT_TRUE(load("[MQTT]\nenabled=false\nPort=invalid\n[Log]\nMQTTLevel=invalid\n")) << "Inactive MQTT settings should not prevent startup.";
	EXPECT_FALSE(mqtt.enabled) << "Explicit deactivation must disable the client.";
	EXPECT_EQ(LOG_NONE, logging.mqttLevel) << "Disabled MQTT must ignore its log level.";
}

TEST_F(GatewayMQTTConfig, LogDefaultsAndOverrides)
{
	ASSERT_TRUE(load("[Log]\nmqttLevel=debug\n")) << "A log level can be set without an MQTT section.";
	EXPECT_EQ(LOG_DEBUG, logging.mqttLevel) << "An explicit threshold overrides the legacy default.";

	ASSERT_TRUE(load("[MQTT]\nAddress=\n[Log]\nmqttLevel=\n")) << "Pi-Star can omit Enabled and leave the threshold empty.";
	EXPECT_TRUE(mqtt.enabled) << "An omitted Enabled key should keep MQTT active.";
	EXPECT_EQ(LOG_INFO, logging.mqttLevel) << "An empty threshold should use the Pi-Star default.";
}

TEST_F(GatewayMQTTConfig, LocalBrokerDefaults)
{
	ASSERT_TRUE(load("[MQTT]\nEnabled=1\nAddress=\nName=\n")) << "Empty optional fields should use local broker defaults.";
	EXPECT_TRUE(mqtt.enabled) << "Enabled=1 should activate MQTT.";
	EXPECT_EQ("127.0.0.1", mqtt.address) << "An empty address should select the local broker.";
	EXPECT_EQ(1883U, mqtt.port) << "The broker port should default to 1883.";
	EXPECT_EQ(60U, mqtt.keepalive) << "The default keepalive should be 60 seconds.";
	EXPECT_EQ("dstar-gateway", mqtt.name) << "The default prefix should match Pi-Star.";
	EXPECT_FALSE(mqtt.authenticate) << "Broker authentication requires explicit activation.";
	EXPECT_EQ(LOG_INFO, logging.mqttLevel) << "The default MQTT threshold should match Pi-Star level 2.";
	EXPECT_FALSE(remote.enabled) << "Enabling MQTT must not enable UDP remote control.";
}

TEST_F(GatewayMQTTConfig, GlobalRemoteSwitch)
{
	ASSERT_TRUE(load("[MQTT]\nenabled=true\n[Remote Commands]\nEnabled=1\n[Log]\nmqttLevel=none\n"))
		<< "Pi-Star can enable remote commands without a UDP password.";
	EXPECT_TRUE(remote.enabled) << "MQTT makes the global Remote switch available.";
	EXPECT_TRUE(remote.password.empty()) << "The gateway must not invent a UDP password.";
	ASSERT_TRUE(load("[MQTT]\nenabled=true\n[Remote]\nenabled=false\npassword=legacy\n"))
		<< "Both transports can be configured with remote control disabled.";
	EXPECT_FALSE(remote.enabled) << "The global switch must disable both command transports.";
	ASSERT_TRUE(load("[MQTT]\nenabled=false\n[Remote]\nenabled=true\npassword=legacy\n"))
		<< "The UDP service must not depend on MQTT.";
	EXPECT_TRUE(remote.enabled) << "Legacy UDP-only configurations remain valid.";
}

TEST_F(GatewayMQTTConfig, IndependentSettings)
{
	ASSERT_TRUE(load("[MQTT]\nenabled=true\naddress=2001:db8:1234:5678:9abc:def0:1234:5678\nport=1884\n"
	                 "keepalive=0\nauthenticate=1\nusername=station\npassword=test\nname=F5ZEE\n"
	                 "[Log]\nmqttLevel=4\nfileLevel=debug\ndisplayLevel=none\n"
	                 "[Remote]\nenabled=true\npassword=legacy\n"))
		<< "A full IPv6 literal and the existing UDP settings should load together.";
	EXPECT_EQ("2001:db8:1234:5678:9abc:def0:1234:5678", mqtt.address) << "The broker address must not be truncated.";
	EXPECT_EQ(1884U, mqtt.port) << "The broker should keep the configured port.";
	EXPECT_EQ(0U, mqtt.keepalive) << "Zero disables MQTT keepalive.";
	EXPECT_EQ("F5ZEE", mqtt.name) << "The topic prefix should preserve its case.";
	EXPECT_TRUE(mqtt.authenticate) << "Authenticate=1 should select the configured credentials.";
	EXPECT_EQ("station", mqtt.username) << "MQTT should use the broker username.";
	EXPECT_TRUE(mqtt.password == "test") << "The broker password should be read independently of UDP.";
	EXPECT_TRUE(remote.enabled) << "UDP remote control should remain enabled.";
	EXPECT_TRUE(remote.password == "legacy") << "MQTT settings must not replace the UDP password.";
	EXPECT_EQ(LOG_WARNING, logging.mqttLevel) << "MQTT level 4 should select warnings.";
	EXPECT_EQ(LOG_DEBUG, logging.fileLevel) << "The file threshold should remain debug.";
	EXPECT_EQ(LOG_NONE, logging.displayLevel) << "The console should remain disabled.";
}

TEST_F(GatewayMQTTConfig, ValidateActiveSettings)
{
	for (const std::string setting : {"port=0", "port=65536", "keepalive=4", "name=bad/+", "authenticate=true", "[Log]\nmqttLevel=7"}) {
		EXPECT_FALSE(load("[MQTT]\nenabled=true\n" + setting + "\n"))
			<< "An active MQTT configuration should reject " << setting;
	}
	ASSERT_TRUE(load("[MQTT]\nenabled=true\naddress=broker.example.org\nkeepalive=5\n[Log]\nmqttLevel=none\n"))
		<< "Loading a hostname should require no DNS lookup or running broker.";
	EXPECT_EQ(LOG_NONE, logging.mqttLevel) << "Disabling MQTT logs should leave other MQTT functions available.";
	EXPECT_TRUE(mqtt.enabled) << "mqttLevel=none must not disable the client.";
}
#else
TEST_F(GatewayMQTTConfig, OnlyUDPWithoutMQTT)
{
	ASSERT_TRUE(load("[MQTT]\nenabled=true\n[Remote Commands]\nEnabled=1\n"))
		<< "A Pi-Star configuration should still load without MQTT support.";
	EXPECT_FALSE(remote.enabled) << "Without MQTT or a UDP password no transport is available.";
	ASSERT_TRUE(load("[MQTT]\nenabled=true\n[Remote]\nenabled=true\npassword=legacy\n"))
		<< "The MQTT section must not interfere with UDP.";
	EXPECT_TRUE(remote.enabled) << "A UDP password permits remote control in a non-MQTT build.";
}

TEST_F(GatewayMQTTConfig, IgnoreMQTTWhenNotCompiled)
{
	ASSERT_TRUE(load("[MQTT]\nenabled=true\nport=invalid\n[Log]\nmqttLevel=invalid\nfileLevel=debug\n"))
		<< "A build without MQTT should ignore all MQTT-specific settings.";
	EXPECT_EQ(LOG_DEBUG, logging.fileLevel) << "File logging should still use the configured threshold.";
}
#endif
}
