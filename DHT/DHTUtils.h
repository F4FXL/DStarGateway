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

#include <algorithm>
#include <cctype>
#include <ctime>
#include <iomanip>
#include <sstream>
#include <string>

namespace DHTUtils
{
    inline std::string trim(const std::string& s)
    {
        const auto first = s.find_first_not_of(' ');
        if (first == std::string::npos)
            return std::string();

        const auto last = s.find_last_not_of(' ');
        return s.substr(first, last - first + 1U);
    }

    inline std::string toUpper(std::string s)
    {
        std::transform(s.begin(), s.end(), s.begin(), [](unsigned char c) {
            return static_cast<char>(std::toupper(c));
        });
        return s;
    }

    /*
     * Normalize a D-Star callsign-like string.
     * This intentionally stays simple for v1.
     */
    inline std::string normalizeCallsign(const std::string& s)
    {
        return toUpper(trim(s));
    }

    inline std::string makeRepeaterKey(const std::string& repeater)
    {
        return "DSTAR/REPEATER/" + normalizeCallsign(repeater);
    }

    inline std::string makeUserKey(const std::string& user)
    {
        return "DSTAR/USER/" + normalizeCallsign(user);
    }

    inline std::string toIso8601Utc(std::time_t t)
    {
        std::tm tm{};
#if defined(_WIN32)
        gmtime_s(&tm, &t);
#else
        gmtime_r(&t, &tm);
#endif
        std::ostringstream ss;
        ss << std::put_time(&tm, "%Y-%m-%dT%H:%M:%SZ");
        return ss.str();
    }

    inline std::string nowIso8601Utc()
    {
        return toIso8601Utc(std::time(nullptr));
    }

    inline std::string futureIso8601Utc(unsigned int seconds)
    {
        return toIso8601Utc(std::time(nullptr) + static_cast<std::time_t>(seconds));
    }

    inline bool parseIso8601Utc(const std::string& s, std::time_t& out)
    {
        std::tm tm{};
        std::istringstream ss(s);
        ss >> std::get_time(&tm, "%Y-%m-%dT%H:%M:%SZ");
        if (ss.fail())
            return false;

#if defined(_WIN32)
        out = _mkgmtime(&tm);
#else
        out = timegm(&tm);
#endif
        return out != static_cast<std::time_t>(-1);
    }

    inline bool isExpired(const std::string& expiresAt)
    {
        std::time_t t{};
        if (!parseIso8601Utc(expiresAt, t))
            return true;

        return std::time(nullptr) >= t;
    }
}