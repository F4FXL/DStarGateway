/*
 * Copyright (c) 2027 by Geoffrey Merck F4FXL / KC3FRA
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

#include "DHTClient.h"
#include "DHTUtils.h"
#include <gtest/gtest.h>
#include <chrono>
#include <thread>

namespace {
using namespace std::chrono_literals;

// Signed puts are asynchronous. Wait for local visibility, without a public
// bootstrap node or a fixed sleep that depends on the speed of the builder.
template<typename Predicate>
bool visible(Predicate predicate)
{
    const auto deadline = std::chrono::steady_clock::now() + 5s;
    do {
        if (predicate())
            return true;
        std::this_thread::sleep_for(20ms);
    } while (std::chrono::steady_clock::now() < deadline);
    return false;
}

TEST(DHTClient, RejectsPortOverflow)
{
    CDHTClient client(65536U, {});
    EXPECT_FALSE(client.start()) << "An invalid port must not wrap to an ephemeral port.";
}

TEST(DHTClient, RestartWithPendingLookups)
{
    // Port zero lets the OS allocate a free port for this isolated node.
    CDHTClient client(0U, {});
    EXPECT_FALSE(client.publishRepeater("F5ZEE  C", "F5ZEE  G", "::1", "test", 1U, 60U));
    for (unsigned int cycle = 0; cycle < 2U; ++cycle) {
        SCOPED_TRACE(cycle);
        ASSERT_TRUE(client.start());
        EXPECT_TRUE(client.start()) << "Starting an active client must be harmless.";
        // A callback may arrive after the deadline or while stop() joins the runner.
        for (unsigned int i = 0; i < 10U; ++i)
            EXPECT_FALSE(client.findUser("MISSING", 0U));
        client.stop();
        client.stop();
        EXPECT_FALSE(client.findRepeater("F5ZEE  C", 10U));
        EXPECT_FALSE(client.publishUser("KC3FRA", "F5ZEE  C", "F5ZEE  G", "::1", "F5ZEE  G", "test", 1U, 60U));
    }
}

TEST(DHTClient, ResolvesOnlyMatchingLiveRepeaters)
{
    CDHTClient client(0U, {});
    ASSERT_TRUE(client.start());
    ASSERT_TRUE(client.publishUser(" kc3fra ", "f5zee  c", "f5zee  g", "192.0.2.1", "F5ZEE  G", "test", 1U, 60U));
    ASSERT_TRUE(visible([&] { return client.findUser("KC3FRA", 200U).has_value(); }));
    EXPECT_FALSE(client.resolveUser("KC3FRA", 200U)) << "Last Heard alone cannot establish a route.";

    ASSERT_TRUE(client.publishRepeater("F5ZEE  C", "F5ZEE  G", "2001:db8::1", "test", 2U, 60U));
    ASSERT_TRUE(visible([&] { return client.findRepeater("F5ZEE  C", 200U).has_value(); }));
    const auto route = client.resolveUser("KC3FRA", 1000U);
    ASSERT_TRUE(route);
    EXPECT_EQ("F5ZEE  C", route->repeater);
    EXPECT_EQ("F5ZEE  G", route->gateway);
    EXPECT_EQ("2001:db8::1", route->host) << "The current repeater address overrides the older user address.";

    ASSERT_TRUE(client.publishUser("F4FXL", "F5ZEE  C", "F5ZOW  G", "::1", "F5ZOW  G", "test", 3U, 60U));
    ASSERT_TRUE(visible([&] { return client.findUser("F4FXL", 200U).has_value(); }));
    EXPECT_FALSE(client.resolveUser("F4FXL", 1000U)) << "The two gateways disagree.";
}

TEST(DHTUtils, PreservesModuleSpacingAndSeparatesKeys)
{
    EXPECT_EQ("DSTAR/REPEATER/F5ZEE  C", DHTUtils::makeRepeaterKey(" f5zee  c "));
    EXPECT_EQ("DSTAR/USER/F5ZEE", DHTUtils::makeUserKey(" f5zee "));
    EXPECT_NE(DHTUtils::makeRepeaterKey("F5ZEE"), DHTUtils::makeUserKey("F5ZEE"));
}

TEST(DHTUtils, RejectsInvalidAndPastExpiry)
{
    EXPECT_TRUE(DHTUtils::isExpired("invalid"));
    EXPECT_TRUE(DHTUtils::isExpired("2000-01-01T00:00:00Z"));
    EXPECT_FALSE(DHTUtils::isExpired(DHTUtils::futureIso8601Utc(60U)));
}
}
