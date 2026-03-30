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

#pragma once

#include <cstdint>
#include <optional>
#include <string>

#include <nlohmann/json.hpp>

/*
 * Optional "last heard" block.
 * Present only for user records.
 */
struct LastHeard
{
    std::string repeater;   // Repeater callsign, e.g. "F1ZXX B"
    std::string gateway;    // Gateway callsign, e.g. "F1ZXX G"
    std::string at;         // UTC timestamp in ISO-8601 format
};

/*
 * Generic DHT record used for both:
 *  - repeater presence
 *  - user presence
 *
 * For repeater records, last_heard is absent.
 * For user records, last_heard describes where the user was heard.
 *
 * The host field is stored only at record level and represents the
 * network address of the publishing gateway.
 */
struct DHTRecord
{
    uint32_t version = 1U;

    std::string kind;       // "repeater" or "user"
    std::string callsign;   // Subject callsign

    std::string gateway;    // Gateway associated with the subject
    std::string publisher;  // Gateway that published the record
    std::string host;       // Hostname or IP address of the publishing gateway

    std::string instance_id;
    std::string published_at;
    std::string expires_at;

    uint64_t seq = 0U;

    std::optional<LastHeard> last_heard;
};

void to_json(nlohmann::json& j, const LastHeard& lh);
void from_json(const nlohmann::json& j, LastHeard& lh);

void to_json(nlohmann::json& j, const DHTRecord& rec);
void from_json(const nlohmann::json& j, DHTRecord& rec);