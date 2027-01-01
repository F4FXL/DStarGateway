/*
 * Copyright (c) 2027 by Geoffrey Merck F4FXL / KC3FRA
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

#include "../../DStarGateway/DStarGatewayConfig.h"
#include <gtest/gtest.h>
#include <algorithm>
#include <cstdlib>
#include <fstream>
#include <string>
#include <unistd.h>

namespace {
class DHTConfig : public ::testing::Test {
protected:
    char path[64] = "/tmp/dstargateway-dht-XXXXXX";

    void SetUp() override
    {
        const int fd = mkstemp(path);
        ASSERT_GE(fd, 0);
        ::close(fd);
    }

    void TearDown() override { ::unlink(path); }

    void writeConfig(const std::string& settings)
    {
        std::ofstream file(path);
        file << "[Gateway]\ncallsign=F5ZEE\n[Repeater_1]\nenabled=true\ntype=hb\nband=C\n" << settings;
        file.close();
        ASSERT_TRUE(file);
    }
};

TEST_F(DHTConfig, DisabledByDefault)
{
    writeConfig("");
    CDStarGatewayConfig config(path);
    ASSERT_TRUE(config.load());
    TDHT dht{};
    config.getDHT(dht);
    EXPECT_FALSE(dht.enabled) << "Existing configurations must not start a DHT node.";
#ifdef USE_OPENDHT
    EXPECT_EQ(42420U, dht.port);
    ASSERT_EQ(1U, dht.bootstrapNodes.size());
    EXPECT_EQ("dstargateway.digital:42420", dht.bootstrapNodes.front());
#endif
}

#ifdef USE_OPENDHT
TEST_F(DHTConfig, ReadsPortAndBootstrapNodes)
{
    writeConfig("[DHT]\nenabled=true\nport=65535\nbootstrapNodes=example.org:42420, 127.0.0.1:42421\n");
    CDStarGatewayConfig config(path);
    ASSERT_TRUE(config.load());
    TDHT dht{};
    config.getDHT(dht);
    EXPECT_TRUE(dht.enabled);
    EXPECT_EQ(65535U, dht.port);
    const auto& nodes = dht.bootstrapNodes;
    ASSERT_EQ(2U, nodes.size()) << "An explicit list must not contact the default node.";
    EXPECT_NE(nodes.end(), std::find(nodes.begin(), nodes.end(), "example.org:42420"));
    EXPECT_NE(nodes.end(), std::find(nodes.begin(), nodes.end(), "127.0.0.1:42421"));
}

TEST_F(DHTConfig, StandaloneBootstrapHasNoUpstream)
{
    writeConfig("[DHT]\nenabled=true\nbootstrapNodes=none\n");
    CDStarGatewayConfig config(path);
    ASSERT_TRUE(config.load());
    TDHT dht{};
    config.getDHT(dht);
    EXPECT_TRUE(dht.enabled);
    EXPECT_TRUE(dht.bootstrapNodes.empty()) << "The seed must not bootstrap itself.";
}

TEST_F(DHTConfig, AcceptsBracketedIPv6Once)
{
    writeConfig("[DHT]\nenabled=true\nbootstrapNodes=[2001:db8::1]:42420, [2001:db8::1]:42420\n");
    CDStarGatewayConfig config(path);
    ASSERT_TRUE(config.load());
    TDHT dht{};
    config.getDHT(dht);
    ASSERT_EQ(1U, dht.bootstrapNodes.size());
    EXPECT_EQ("[2001:db8::1]:42420", dht.bootstrapNodes.front());
}

TEST_F(DHTConfig, RejectsMalformedBootstrapNodes)
{
    for (const std::string node : {"host:42420x", "host:0", "[bad]:42", "2001:db8::1:42420"}) {
        SCOPED_TRACE(node);
        writeConfig("[DHT]\nenabled=true\nbootstrapNodes=" + node + "\n");
        CDStarGatewayConfig config(path);
        EXPECT_FALSE(config.load()) << "Do not silently contact another network after a typo.";
    }
}

TEST_F(DHTConfig, RejectsInvalidListenPorts)
{
    for (const std::string port : {"0", "65536", "42420x"}) {
        SCOPED_TRACE(port);
        writeConfig("[DHT]\nenabled=true\nport=" + port + "\n");
        CDStarGatewayConfig config(path);
        EXPECT_FALSE(config.load()) << "An invalid listen port must fail before client construction.";
    }
}
#else
TEST_F(DHTConfig, IgnoresSectionWithoutOpenDHT)
{
    writeConfig("[DHT]\nenabled=true\nport=65536\n");
    CDStarGatewayConfig config(path);
    ASSERT_TRUE(config.load()) << "An unsupported optional section must not prevent startup.";
    TDHT dht{};
    config.getDHT(dht);
    EXPECT_FALSE(dht.enabled);
}
#endif
}
