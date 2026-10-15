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

#include "DHTClient.h"
#include "DHTUtils.h"

#include <chrono>
#include <condition_variable>
#include <ctime>
#include <utility>
#include <boost/algorithm/string.hpp>
#include <nlohmann/json.hpp>

using nlohmann::json;

CDHTClient::CDHTClient() :
    m_running(false),
    m_identity(dht::crypto::generateIdentity())
{
}

CDHTClient::~CDHTClient()
{
    stop();
}

bool CDHTClient::start(in_port_t listenPort,
                       const std::vector<std::string>& bootstrapNodes,
                       bool enablePublicNodeMode)
{
    std::lock_guard<std::mutex> lock(m_mutex);

    if (m_running)
        return true;

    try {
        /*
         * OpenDHT runs an embedded node locally and then joins an existing
         * network through one or more bootstrap nodes.
         */
        m_node.run(listenPort, m_identity, enablePublicNodeMode);

        for (const auto& node : bootstrapNodes) {
            std::vector<std::string> nodeparts;
            boost::split(nodeparts, node, boost::is_any_of(":"));
            if (nodeparts.size() != 2)
                continue;
            m_node.bootstrap(nodeparts[0], nodeparts[1]);
        }

        m_running = true;
        return true;
    } catch (...) {
        return false;
    }
}

void CDHTClient::stop()
{
    std::lock_guard<std::mutex> lock(m_mutex);

    if (!m_running)
        return;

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

    std::mutex waitMutex;
    std::condition_variable cv;
    bool done = false;

    {
        std::lock_guard<std::mutex> lock(m_mutex);

        if (!m_running)
            return out;

        try {
            /*
             * OpenDHT get() is callback-based. This wrapper turns it into a
             * short blocking wait for easier use.
             */
            m_node.get(
                dht::InfoHash::get(key),
                [&](const std::vector<std::shared_ptr<dht::Value>>& values) {
                    for (const auto& v : values) {
                        if (!v)
                            continue;

                        try {
                            const std::string payload = fromBytes(v->data);
                            const json j = json::parse(payload, nullptr, false);
                            if (j.is_discarded())
                                continue;

                            DHTRecord rec = j.get<DHTRecord>();
                            out.push_back(std::move(rec));
                        } catch (...) {
                            /*
                             * Ignore malformed or unexpected values.
                             */
                        }
                    }

                    {
                        std::lock_guard<std::mutex> doneLock(waitMutex);
                        done = true;
                    }
                    cv.notify_one();

                    /*
                     * Return false to stop listening after the initial result set.
                     */
                    return false;
                });
        } catch (...) {
            return out;
        }
    }

    std::unique_lock<std::mutex> lk(waitMutex);
    cv.wait_for(lk, std::chrono::milliseconds(timeoutMs), [&]() { return done; });

    return out;
}

std::optional<DHTRecord> CDHTClient::findRepeater(const std::string& repeaterCallsign,
                                                  unsigned int timeoutMs) const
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

std::optional<DHTRecord> CDHTClient::findUser(const std::string& userCallsign,
                                              unsigned int timeoutMs) const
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

std::optional<ResolvedUser> CDHTClient::resolveUser(const std::string& userCallsign,
                                                    unsigned int timeoutMs) const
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