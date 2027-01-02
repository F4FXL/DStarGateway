/*
 * Copyright (c) 2027 by Geoffrey Merck F4FXL / KC3FRA
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

#include "DHTClient.h"
#include "DHTPeerCache.h"
#include <gtest/gtest.h>
#include <chrono>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <thread>

namespace {
class DHTPeerCacheTest : public ::testing::Test {
protected:
    void SetUp() override
    {
        char dir[] = "/tmp/dgw-peers-XXXXXX";
        ASSERT_NE(nullptr, mkdtemp(dir));
        path = std::string(dir) + "/peers";
    }

    void TearDown() override
    {
        if (!path.empty())
            std::filesystem::remove_all(std::filesystem::path(path).parent_path());
    }

    std::string path;
};

TEST_F(DHTPeerCacheTest, RetainsRecentPeersAcrossPartitions)
{
    // One family disappears and then the whole table empties. Only fresh contacts survive.
    constexpr std::time_t now = 1700000000;
    const dht::NodeExport a{{}, dht::SockAddr::resolve("127.0.0.1", "42421").at(0)};
    const dht::NodeExport b{{}, dht::SockAddr::resolve("::1", "42422").at(0)};
    EXPECT_TRUE(DHTPeerCache::load(path, true, true, now).empty());
    ASSERT_TRUE(DHTPeerCache::save(path, {a, b, a}, now));
    ASSERT_TRUE(DHTPeerCache::save(path, {b}, now + 60));
    ASSERT_TRUE(DHTPeerCache::save(path, {}, now + 90));
    const auto v4 = DHTPeerCache::load(path, true, false, now + 100);
    ASSERT_EQ(1U, v4.size());
    EXPECT_TRUE(a.addr.equals(v4.front()));
    const auto v6 = DHTPeerCache::load(path, false, true, now + 100);
    ASSERT_EQ(1U, v6.size());
    EXPECT_TRUE(b.addr.equals(v6.front()));
    const auto fresh = DHTPeerCache::load(path, true, true, now + 86400);
    ASSERT_EQ(1U, fresh.size());
    EXPECT_TRUE(b.addr.equals(fresh.front()));
    EXPECT_TRUE(DHTPeerCache::load(path, true, true, now + 86460).empty());
}

TEST_F(DHTPeerCacheTest, RejectsInvalidEntriesAndBoundsFanout)
{
    // Invalid lines must not cause DNS lookups or mask valid endpoints.
    std::ofstream out(path);
    out << "garbage\n100 example.org 80\n101 ::1 1234\n100 :: 12\n"
        << "100 127.0.0.1 0\n100 127.0.0.1 65536\n100 127.0.0.1 -1\n";
    out.close();
    EXPECT_TRUE(DHTPeerCache::load(path, true, true, 100).empty());
    out.open(path);
    for (unsigned int port = 1; port <= 48; ++port)
        out << "100 127.0.0.1 " << port << "\n100 ::1 " << port << "\n";
    out.close();
    EXPECT_EQ(64U, DHTPeerCache::load(path, true, true, 100).size());
    EXPECT_FALSE(DHTPeerCache::save(path + "/missing", {{{}, dht::SockAddr::resolve("::1", "1234").at(0)}}, 100));
}

template<typename Predicate>
bool waitUntil(Predicate ready)
{
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(10);
    do {
        if (ready())
            return true;
        std::this_thread::sleep_for(std::chrono::milliseconds(50));
    } while (std::chrono::steady_clock::now() < deadline);
    return false;
}

TEST_F(DHTPeerCacheTest, StandaloneSeedRejoinsFromDisk)
{
    // Learn an ephemeral loopback endpoint, then recreate the seed without any configured bootstrap.
    dht::DhtRunner peer;
    dht::DhtRunner::Config config;
    config.bind4 = dht::SockAddr::resolve("127.0.0.1", "0").at(0);
    peer.run(config, {});
    const auto port = peer.getBoundPort(AF_INET);
    ASSERT_NE(0U, port);
    {
        CDHTClient seed(0U, {"127.0.0.1:" + std::to_string(port)}, "127.0.0.1", "", path);
        ASSERT_TRUE(seed.start());
        ASSERT_TRUE(waitUntil([&] { return seed.getStatus().find("good=1,") != std::string::npos; }));
        // Simulate elapsed gateway time without sleeping for the checkpoint intervals.
        seed.clock(59999U);
        EXPECT_FALSE(std::filesystem::exists(path));
        seed.clock(1U);
        // The asynchronous snapshot must be usable even before a clean shutdown.
        ASSERT_TRUE(waitUntil([&] { return std::filesystem::exists(path); }));
        ASSERT_TRUE(std::filesystem::remove(path));
        seed.clock(899999U);
        EXPECT_FALSE(std::filesystem::exists(path));
        seed.clock(1U);
        ASSERT_TRUE(waitUntil([&] { return std::filesystem::exists(path); }));
        ASSERT_TRUE(std::filesystem::remove(path));
        seed.stop();
    }
    const auto saved = DHTPeerCache::load(path, true, false, std::time(nullptr));
    ASSERT_EQ(1U, saved.size());
    EXPECT_EQ(port, saved.front().getPort());
    CDHTClient restored(0U, {}, "127.0.0.1", "", path);
    ASSERT_TRUE(restored.start());
    EXPECT_TRUE(waitUntil([&] { return restored.getStatus().find("good=1,") != std::string::npos; }));
    restored.stop();
    peer.join();
}
}
