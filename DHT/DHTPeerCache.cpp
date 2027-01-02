/*
 * Copyright (c) 2027 by Geoffrey Merck F4FXL / KC3FRA
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

#include "DHTPeerCache.h"

#include <arpa/inet.h>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <set>
#include <sstream>
#include <unistd.h>

namespace {
constexpr unsigned int MAX_PER_FAMILY = 32U;
constexpr std::time_t MAX_AGE = 24 * 60 * 60;

struct Contact {
    std::time_t seen;
    dht::SockAddr address;
};

class Contacts {
public:
    void add(const dht::SockAddr& address, std::time_t seen)
    {
        const auto family = address.getFamily();
        if (family != AF_INET && family != AF_INET6)
            return;

        auto& count = family == AF_INET ? m_ipv4 : m_ipv6;
        if (count >= MAX_PER_FAMILY || !address.getPort() || address.isUnspecified())
            return;

        if (m_unique.insert(address).second) {
            entries.push_back({seen, address});
            ++count;
        }
    }

    void read(const std::string& path, std::time_t now)
    {
        // Only accept numeric endpoints. Bound both the file and individual lines.
        std::ifstream input(path, std::ios::ate);
        if (!input || input.tellg() > 8192)
            return;
        input.seekg(0);
        char line[128];
        while (input.getline(line, sizeof(line))) {
            std::istringstream row(line);
            std::time_t seen;
            std::string host;
            int port;
            char extra;
            if (!(row >> seen >> host >> port) || (row >> extra) || port < 1 || port > 65535 ||
                seen <= 0 || seen > now || now - seen >= MAX_AGE)
                continue;

            dht::SockAddr address;
            address.setFamily(host.find(':') == std::string::npos ? AF_INET : AF_INET6);
            void* ip = address.getFamily() == AF_INET
                ? static_cast<void*>(&address.getIPv4().sin_addr)
                : static_cast<void*>(&address.getIPv6().sin6_addr);
            if (inet_pton(address.getFamily(), host.c_str(), ip) != 1)
                continue;
            address.setPort(port);
            add(address, seen);
        }
    }

    std::vector<Contact> entries;

private:
    unsigned int m_ipv4 = 0U;
    unsigned int m_ipv6 = 0U;
    std::set<dht::SockAddr> m_unique;
};
}

std::vector<dht::SockAddr> DHTPeerCache::load(const std::string& path, bool ipv4, bool ipv6, std::time_t now)
{
    Contacts contacts;
    contacts.read(path, now);
    std::vector<dht::SockAddr> result;
    for (const auto& entry : contacts.entries) {
        if (entry.address.getFamily() == AF_INET ? ipv4 : ipv6)
            result.push_back(entry.address);
    }
    return result;
}

bool DHTPeerCache::save(const std::string& path, const std::vector<dht::NodeExport>& peers, std::time_t now)
{
    Contacts contacts;
    for (const auto& peer : peers)
        contacts.add(peer.addr, now);
    if (contacts.entries.empty())
        return true;

    // Keep previously reachable peers during a partition without refreshing their age.
    contacts.read(path, now);
    std::ostringstream data;
    for (const auto& entry : contacts.entries) {
        const auto& address = entry.address;
        char host[INET6_ADDRSTRLEN];
        const void* ip = address.getFamily() == AF_INET
            ? static_cast<const void*>(&address.getIPv4().sin_addr)
            : static_cast<const void*>(&address.getIPv6().sin6_addr);
        if (!inet_ntop(address.getFamily(), ip, host, sizeof(host)))
            return false;
        data << entry.seen << ' ' << host << ' ' << address.getPort() << '\n';
    }

    // Replace the previous snapshot only after a complete write in the same directory.
    const auto bytes = data.str();
    auto temp = path + ".XXXXXX";
    const int fd = mkstemp(temp.data());
    if (fd < 0)
        return false;
    const auto written = write(fd, bytes.data(), bytes.size());
    if (close(fd) == 0 && written == static_cast<ssize_t>(bytes.size()) &&
        std::rename(temp.c_str(), path.c_str()) == 0)
        return true;
    std::remove(temp.c_str());
    return false;
}
