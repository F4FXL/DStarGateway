/*
 *   Copyright (c) 2026-2027 by Geoffrey Merck F4FXL / KC3FRA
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

#include "DHTClient.h"
#include "DHTUtils.h"
#include "DHTPeerCache.h"
#include "../BaseCommon/Log.h"

#include <chrono>
#include <condition_variable>
#include <ctime>
#include <memory>
#include <utility>
#include <sstream>
#include <nlohmann/json.hpp>

using nlohmann::json;

CDHTClient::CDHTClient(unsigned int listenPort, const std::vector<std::string>& bootstrapNodes,
                       const std::string& address4, const std::string& address6,
                       const std::string& peerCache) :
    m_listenPort(listenPort),
    m_bootstrapNodes(bootstrapNodes),
    m_address4(address4),
    m_address6(address6),
    m_peerCache(peerCache),
    m_running(false),
    m_statusTimer(1000U, 10U),
    m_peerCacheTimer(1000U),
    m_identity(dht::crypto::generateIdentity())
{
}

CDHTClient::~CDHTClient()
{
    stop();
}

bool CDHTClient::start()
{
    std::lock_guard<std::mutex> lock(m_mutex);

    if (m_running)
        return true;

    if (m_listenPort > 65535U || (m_address4.empty() && m_address6.empty()))
        return false;

    bool started = false;
    try {
        // Use the gateway's validated local literals. An empty address disables that family.
        dht::DhtRunner::Config config;
        config.dht_config.id = m_identity;
        const auto service = std::to_string(m_listenPort);
        if (!m_address4.empty())
            config.bind4 = dht::SockAddr::resolve(m_address4, service).at(0);
        if (!m_address6.empty())
            config.bind6 = dht::SockAddr::resolve(m_address6, service).at(0);

        m_node.run(config, {});
        started = true;
        for (const auto& node : m_bootstrapNodes)
            m_node.bootstrap(node);

        // Probe saved endpoints even on a standalone seed. A returning peer may have a new ID.
        if (!m_peerCache.empty()) {
            try {
                auto peers = DHTPeerCache::load(m_peerCache, !m_address4.empty(), !m_address6.empty(), std::time(nullptr));
                if (!peers.empty()) {
                    CLog::logInfo("OpenDHT: probing %zu cached endpoints", peers.size());
                    m_node.bootstrap(std::move(peers));
                }
            } catch (const std::exception& e) {
                CLog::logWarning("OpenDHT: cannot restore peer cache: %s", e.what());
            }
        }

        m_lastStatus = readStatus();
        CLog::logInfo("OpenDHT: %s", m_lastStatus.c_str());
        m_statusTimer.start();
        if (!m_peerCache.empty())
            m_peerCacheTimer.start(60U);
        m_running = true;
        return true;
    } catch (...) {
        if (started)
            m_node.join();
        return false;
    }
}

std::string CDHTClient::getStatus()
{
    std::lock_guard<std::mutex> lock(m_mutex);
    return m_running ? readStatus() : "stopped";
}

void CDHTClient::clock(unsigned int ms)
{
    std::lock_guard<std::mutex> lock(m_mutex);
    if (!m_running)
        return;

    m_peerCacheTimer.clock(ms);
    if (m_peerCacheTimer.hasExpired()) {
        checkpointPeers();
        m_peerCacheTimer.start(15U * 60U);
    }

    m_statusTimer.clock(ms);
    if (m_statusTimer.hasExpired()) {
        const auto status = readStatus();
        if (status != m_lastStatus) {
            CLog::logInfo("OpenDHT: %s", status.c_str());
            m_lastStatus = status;
        }
        m_statusTimer.start();
    }
}

std::string CDHTClient::readStatus()
{
    std::ostringstream status;
    const auto info = m_node.getNodeInfo();
    auto describe = [&](int family, unsigned int port, const dht::NodeStats& stats) {
        if (!port) {
            status << "not bound";
            return;
        }
        // Peer observations may be private or loopback addresses on a test network.
        const auto addresses = m_node.getPublicAddress(family);
        status << "UDP " << port << ", good=" << stats.good_nodes
               << ", known=" << stats.getKnownNodes() << ", public IP="
               << (addresses.empty() ? "unknown" : addresses.front().toString());
    };
    status << "IPv4: ";
    describe(AF_INET, info.bound4, info.ipv4);
    status << " | IPv6: ";
    describe(AF_INET6, info.bound6, info.ipv6);
    return status.str();
}

namespace {
void savePeers(const std::string& path, const std::vector<dht::NodeExport>& peers)
{
    if (!DHTPeerCache::save(path, peers, std::time(nullptr)))
        CLog::logWarning("OpenDHT: cannot write peer cache %s", path.c_str());
}
}

void CDHTClient::checkpointPeers()
{
    try {
        if (m_checkpoint.valid()) {
            if (m_checkpoint.wait_for(std::chrono::seconds(0)) != std::future_status::ready)
                return;
            m_checkpoint.get();
        }
        // Keep disk I/O off the gateway processing thread.
        auto peers = m_node.exportNodes();
        if (!peers.empty())
            m_checkpoint = std::async(std::launch::async, savePeers, m_peerCache, std::move(peers));
    } catch (const std::exception& e) {
        CLog::logWarning("OpenDHT: cannot checkpoint peers: %s", e.what());
    }
}

void CDHTClient::stop()
{
    std::lock_guard<std::mutex> lock(m_mutex);

    if (!m_running)
        return;

    m_statusTimer.stop();
    m_peerCacheTimer.stop();
    if (!m_peerCache.empty()) {
        try {
            if (m_checkpoint.valid())
                m_checkpoint.wait();
            savePeers(m_peerCache, m_node.exportNodes());
        } catch (const std::exception& e) {
            CLog::logWarning("OpenDHT: cannot save peers: %s", e.what());
        }
    }

    try {
        /*
         * join() stops the node and waits for OpenDHT threads to terminate.
         */
        m_node.join();
    } catch (...) {
    }

    m_running = false;
}

bool CDHTClient::publishRepeater(const std::string& repeaterCallsign,
                                 const std::string& gatewayCallsign,
                                 const std::string& host,
                                 const std::string& instanceId,
                                 uint64_t seq,
                                 unsigned int ttlSeconds)
{
    DHTRecord rec;
    rec.kind         = "repeater";
    rec.callsign     = DHTUtils::normalizeCallsign(repeaterCallsign);
    rec.gateway      = DHTUtils::normalizeCallsign(gatewayCallsign);
    rec.publisher    = DHTUtils::normalizeCallsign(gatewayCallsign);
    rec.host         = host;
    rec.instance_id  = instanceId;
    rec.published_at = DHTUtils::nowIso8601Utc();
    rec.expires_at   = DHTUtils::futureIso8601Utc(ttlSeconds);
    rec.seq          = seq;

    return publishRecord(DHTUtils::makeRepeaterKey(rec.callsign), rec);
}

bool CDHTClient::publishUser(const std::string& userCallsign,
                             const std::string& heardOnRepeater,
                             const std::string& heardOnGateway,
                             const std::string& host,
                             const std::string& publisherGateway,
                             const std::string& instanceId,
                             uint64_t seq,
                             unsigned int ttlSeconds)
{
    const std::string now = DHTUtils::nowIso8601Utc();

    DHTRecord rec;
    rec.kind         = "user";
    rec.callsign     = DHTUtils::normalizeCallsign(userCallsign);
    rec.gateway      = DHTUtils::normalizeCallsign(heardOnGateway);
    rec.publisher    = DHTUtils::normalizeCallsign(publisherGateway);
    rec.host         = host;
    rec.instance_id  = instanceId;
    rec.published_at = now;
    rec.expires_at   = DHTUtils::futureIso8601Utc(ttlSeconds);
    rec.seq          = seq;

    rec.last_heard = LastHeard{
        DHTUtils::normalizeCallsign(heardOnRepeater),
        DHTUtils::normalizeCallsign(heardOnGateway),
        now
    };

    return publishRecord(DHTUtils::makeUserKey(rec.callsign), rec);
}

bool CDHTClient::publishRecord(const std::string& key, const DHTRecord& record)
{
    std::lock_guard<std::mutex> lock(m_mutex);

    if (!m_running)
        return false;

    try {
        const std::string payload = json(record).dump();
        const std::vector<uint8_t> bytes = toBytes(payload);

        /*
         * putSigned() stores a signed value using this node identity.
         */
        m_node.putSigned(dht::InfoHash::get(key), bytes);
        return true;
    } catch (...) {
        return false;
    }
}

std::vector<DHTRecord> CDHTClient::getRecords(const std::string& key,
                                              unsigned int timeoutMs)
{
    std::vector<DHTRecord> out;

    // OpenDHT may deliver the first batch after the caller has timed out.
    struct Lookup {
        std::mutex mutex;
        std::condition_variable cv;
        bool done = false;
        std::vector<std::shared_ptr<dht::Value>> values;
    };
    auto lookup = std::make_shared<Lookup>();

    {
        std::lock_guard<std::mutex> lock(m_mutex);
        if (!m_running)
            return out;

        try {
            m_node.get(dht::InfoHash::get(key),
                [lookup](const std::vector<std::shared_ptr<dht::Value>>& values) {
                    std::lock_guard<std::mutex> guard(lookup->mutex);
                    lookup->values = values;
                    lookup->done = true;
                    lookup->cv.notify_one();
                    return false;
                },
                [lookup](bool) {
                    // A lookup can complete without delivering any values.
                    std::lock_guard<std::mutex> guard(lookup->mutex);
                    lookup->done = true;
                    lookup->cv.notify_one();
                });
        } catch (...) {
            return out;
        }
    }

    std::unique_lock<std::mutex> lock(lookup->mutex);
    if (!lookup->cv.wait_for(lock, std::chrono::milliseconds(timeoutMs),
                             [&lookup]() { return lookup->done; }))
        return out;

    auto values = std::move(lookup->values);
    lock.unlock();
    for (const auto& value : values) {
        if (!value)
            continue;

        try {
            const json j = json::parse(fromBytes(value->data), nullptr, false);
            if (!j.is_discarded())
                out.push_back(j.get<DHTRecord>());
        } catch (const json::exception&) {
            // Ignore malformed or unexpected records.
        }
    }

    return out;
}

std::optional<DHTRecord> CDHTClient::findRepeater(const std::string& repeaterCallsign, unsigned int timeoutMs)
{
    const auto records = getRecords(DHTUtils::makeRepeaterKey(repeaterCallsign), timeoutMs);

    std::optional<DHTRecord> best;
    for (const auto& rec : records) {
        if (rec.kind != "repeater")
            continue;
        if (!isRecordUsable(rec))
            continue;

        if (!best.has_value() || isBetterRecord(rec, *best))
            best = rec;
    }

    return best;
}

std::optional<DHTRecord> CDHTClient::findUser(const std::string& userCallsign, unsigned int timeoutMs)
{
    const auto records = getRecords(DHTUtils::makeUserKey(userCallsign), timeoutMs);

    std::optional<DHTRecord> best;
    for (const auto& rec : records) {
        if (rec.kind != "user")
            continue;
        if (!rec.last_heard.has_value())
            continue;
        if (!isRecordUsable(rec))
            continue;

        if (!best.has_value() || isBetterRecord(rec, *best))
            best = rec;
    }

    return best;
}

std::optional<ResolvedUser> CDHTClient::resolveUser(const std::string& userCallsign, unsigned int timeoutMs)
{
    /*
     * Step 1: find the best current user record.
     */
    const auto userRec = findUser(userCallsign, timeoutMs);
    if (!userRec || !userRec->last_heard.has_value())
        return std::nullopt;

    const auto& lh = *userRec->last_heard;

    /*
     * Step 2: verify that the repeater is still alive.
     */
    const auto repeaterRec = findRepeater(lh.repeater, timeoutMs);
    if (!repeaterRec)
        return std::nullopt;

    /*
     * Optional consistency check: the repeater record should point to the
     * same gateway as the user record.
     */
    if (DHTUtils::normalizeCallsign(repeaterRec->gateway) !=
        DHTUtils::normalizeCallsign(lh.gateway))
        return std::nullopt;

    ResolvedUser result;
    result.repeater = lh.repeater;
    result.gateway  = lh.gateway;
    result.host     = repeaterRec->host;

    return result;
}

std::vector<uint8_t> CDHTClient::toBytes(const std::string& s)
{
    return std::vector<uint8_t>(s.begin(), s.end());
}

std::string CDHTClient::fromBytes(const std::vector<uint8_t>& data)
{
    return std::string(data.begin(), data.end());
}

bool CDHTClient::isRecordUsable(const DHTRecord& rec)
{
    if (rec.version != 1U)
        return false;

    if (rec.callsign.empty())
        return false;

    if (rec.publisher.empty())
        return false;

    if (rec.host.empty())
        return false;

    if (DHTUtils::isExpired(rec.expires_at))
        return false;

    return true;
}

bool CDHTClient::isBetterRecord(const DHTRecord& lhs, const DHTRecord& rhs)
{
    std::time_t lhsTime{};
    std::time_t rhsTime{};

    const bool lhsOk = DHTUtils::parseIso8601Utc(lhs.published_at, lhsTime);
    const bool rhsOk = DHTUtils::parseIso8601Utc(rhs.published_at, rhsTime);

    if (lhsOk && rhsOk) {
        if (lhsTime != rhsTime)
            return lhsTime > rhsTime;
    }

    return lhs.seq > rhs.seq;
}