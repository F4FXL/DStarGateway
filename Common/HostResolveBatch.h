/*
 * Copyright (C) 2027 Luc Engelmann (LX1IQ)
 * Copyright (c) 2027 by Geoffrey Merck F4FXL / KC3FRA
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

#pragma once

#include <algorithm>
#include <atomic>
#include <cstddef>
#include <future>
#include <stdexcept>
#include <system_error>
#include <vector>

namespace HostResolveBatch {

constexpr std::size_t MAX_WORKERS = 8U;

template<typename Result, typename Resolver>
bool run(std::vector<Result>& results,
         const std::atomic<bool>& stop,
         Resolver resolve)
{
    if (stop.load(std::memory_order_relaxed))
        return false;

    if (results.empty())
        return true;

    const std::size_t count =
        std::min(results.size(), MAX_WORKERS);

    std::atomic<std::size_t> next{0U};

    auto worker = [&]() {
        while (!stop.load(std::memory_order_relaxed)) {
            const auto index =
                next.fetch_add(1U, std::memory_order_relaxed);

            if (index >= results.size())
                return;

            if (stop.load(std::memory_order_relaxed))
                return;

            results[index] = resolve(index);
        }
    };

    std::vector<std::future<void>> workers;
    workers.reserve(count);

    for (std::size_t i = 0U; i < count; ++i) {
        try {
            workers.emplace_back(std::async(std::launch::async, worker));
        } catch (const std::system_error&) {
            // Process remaining entries alongside any workers already started.
            worker();
            break;
        }
    }

    for (auto& task : workers)
        task.get();

    return !stop.load(std::memory_order_relaxed);
}

}
