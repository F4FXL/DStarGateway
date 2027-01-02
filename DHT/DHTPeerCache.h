/*
 * Copyright (c) 2027 by Geoffrey Merck F4FXL / KC3FRA
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

#pragma once

#include <opendht/node_export.h>
#include <opendht/sockaddr.h>
#include <ctime>
#include <string>
#include <vector>

namespace DHTPeerCache {
    std::vector<dht::SockAddr> load(const std::string& path, bool ipv4, bool ipv6, std::time_t now);
    bool save(const std::string& path, const std::vector<dht::NodeExport>& peers, std::time_t now);
}
