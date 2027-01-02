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

#pragma once

#include "DHTRecord.h"
#include "../BaseCommon/Timer.h"

#include <cstdint>
#include <future>
#include <mutex>
#include <optional>
#include <string>
#include <vector>

#include <opendht.h>

/*
 * Result of a resolved user lookup.
 * This is the structure directly usable by DStarGateway routing logic.
 */
struct ResolvedUser
{
    std::string repeater;  // Target repeater, e.g. "F1ZXX B"
    std::string gateway;   // Target gateway, e.g. "F1ZXX G"
    std::string host;      // Hostname or IP address to connect to
};

/*
 * Small OpenDHT wrapper for DStarGateway.
 *
 * This class:
 *  - starts an embedded OpenDHT node
 *  - bootstraps to known nodes
 *  - publishes signed JSON records
 *  - retrieves repeater/user records
 *  - resolves a user into routing information
 */
class CDHTClient
{
public:
    CDHTClient(unsigned int listenPort, const std::vector<std::string>& bootstrapNodes,
               const std::string& address4 = "0.0.0.0", const std::string& address6 = "::",
               const std::string& peerCache = "");
    ~CDHTClient();

    bool start();
    void stop();
    void clock(unsigned int ms);
    std::string getStatus();

    bool publishRepeater(const std::string& repeaterCallsign,
                         const std::string& gatewayCallsign,
                         const std::string& host,
                         const std::string& instanceId,
                         uint64_t seq,
                         unsigned int ttlSeconds);

    bool publishUser(const std::string& userCallsign,
                     const std::string& heardOnRepeater,
                     const std::string& heardOnGateway,
                     const std::string& host,
                     const std::string& publisherGateway,
                     const std::string& instanceId,
                     uint64_t seq,
                     unsigned int ttlSeconds);

    /*
     * Find the best currently usable repeater record for a callsign.
     */
    std::optional<DHTRecord> findRepeater(const std::string& repeaterCallsign, unsigned int timeoutMs = 2000U);

    /*
     * Find the best currently usable user record for a callsign.
     */
    std::optional<DHTRecord> findUser(const std::string& userCallsign, unsigned int timeoutMs = 2000U);

    /*
     * Resolve a user into final routing information.
     *
     * This function:
     *  1. finds the best user record
     *  2. verifies that the corresponding repeater is still alive
     *  3. returns host/gateway/repeater ready for routing logic
     */
    std::optional<ResolvedUser> resolveUser(const std::string& userCallsign,
                                            unsigned int timeoutMs = 2000U);

private:
    // Called with m_mutex held while the runner is active.
    std::string readStatus();
    void checkpointPeers();

    bool publishRecord(const std::string& key, const DHTRecord& record);

    std::vector<DHTRecord> getRecords(const std::string& key,
                                      unsigned int timeoutMs);

    static std::vector<uint8_t> toBytes(const std::string& s);
    static std::string fromBytes(const std::vector<uint8_t>& data);

    static bool isRecordUsable(const DHTRecord& rec);
    static bool isBetterRecord(const DHTRecord& lhs, const DHTRecord& rhs);

private:
    const unsigned int m_listenPort;
    const std::vector<std::string> m_bootstrapNodes;
    const std::string m_address4;
    const std::string m_address6;
    const std::string m_peerCache;
    std::future<void> m_checkpoint;
    std::mutex m_mutex;
    bool m_running;
    CTimer m_statusTimer;
    CTimer m_peerCacheTimer;
    std::string m_lastStatus;
    dht::DhtRunner m_node;
    dht::crypto::Identity m_identity;
};