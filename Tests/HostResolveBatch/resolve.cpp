/*
 * Copyright (C) 2027 Luc Engelmann (LX1IQ)
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

#include <gtest/gtest.h>
#include "HostResolveBatch.h"
#include <chrono>
#include <thread>

using namespace std::chrono_literals;

TEST(HostResolveBatchTests, OrderedResultsAndBoundedWorkers)
{
    std::atomic<bool> stop{false};
    std::atomic<unsigned int> active{0U};
    std::atomic<unsigned int> peak{0U};
    std::vector<unsigned int> results(128U, 0U);

    EXPECT_TRUE(HostResolveBatch::run(
        results, stop,
        [&](std::size_t index) {
            unsigned int current = ++active;
            unsigned int old = peak.load();

            while (current > old &&
                   !peak.compare_exchange_weak(old, current)) {
            }

            std::this_thread::sleep_for(10ms);
            --active;

            return static_cast<unsigned int>(index + 1U);
        }));

    for (std::size_t i = 0U; i < results.size(); ++i)
        EXPECT_EQ(results[i], i + 1U);

    EXPECT_GT(peak.load(), 1U);
    EXPECT_LE(peak.load(), HostResolveBatch::MAX_WORKERS);
}

TEST(HostResolveBatchTests, CancellationStopsScheduling)
{
    std::atomic<bool> stop{false};
    std::atomic<unsigned int> started{0U};

    std::promise<void> release;
    auto gate = release.get_future().share();

    std::vector<unsigned int> results(128U, 0U);

    auto task = std::async(std::launch::async, [&]() {
        return HostResolveBatch::run(
            results, stop,
            [&](std::size_t index) {
                ++started;
                gate.wait();
                return static_cast<unsigned int>(index + 1U);
            });
    });

    const auto deadline =
        std::chrono::steady_clock::now() + 10s;

    while (started.load() < HostResolveBatch::MAX_WORKERS &&
           std::chrono::steady_clock::now() < deadline)
        std::this_thread::sleep_for(1ms);

    // Always release the workers, even if the deadline elapsed.
    stop.store(true);
    release.set_value();

    EXPECT_FALSE(task.get());
    EXPECT_EQ(started.load(), HostResolveBatch::MAX_WORKERS);

    for (std::size_t i = HostResolveBatch::MAX_WORKERS;
         i < results.size(); ++i)
        EXPECT_EQ(results[i], 0U);
}

TEST(HostResolveBatchTests, PreCancelledBatchDoesNotResolve)
{
    std::atomic<bool> stop{true};
    std::atomic<unsigned int> calls{0U};
    std::vector<unsigned int> results(16U, 0U);

    EXPECT_FALSE(HostResolveBatch::run(
        results, stop,
        [&](std::size_t) {
            ++calls;
            return 1U;
        }));

    EXPECT_EQ(calls.load(), 0U);
}

TEST(HostResolveBatchTests, PropagatesWorkerException)
{
    std::atomic<bool> stop{false};
    std::vector<unsigned int> results(16U, 0U);

    EXPECT_THROW(
        HostResolveBatch::run(
            results, stop,
            [](std::size_t) -> unsigned int {
                throw std::runtime_error("Resolver exception");
            }),
        std::runtime_error);
}
