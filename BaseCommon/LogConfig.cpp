/*
 *   Copyright (c) 2021-2026 by Geoffrey Merck F4FXL / KC3FRA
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

#include "LogConfig.h"
#include "Config.h"
#include "Log.h"
#include "Utils.h"

#include <unordered_map>

bool CLogConfig::getLevel(const CConfig& cfg, const std::string& section, const std::string& key, LOG_SEVERITY& level, LOG_SEVERITY defaultLevel)
{
    // Pi-Star distinguishes Message (2) from Info (3). Both map to LOG_INFO.
    static const std::unordered_map<std::string, LOG_SEVERITY> levels = {
        {"none", LOG_NONE},       {"0", LOG_NONE},
        {"debug", LOG_DEBUG},     {"1", LOG_DEBUG},
        {"info", LOG_INFO},       {"2", LOG_INFO}, {"3", LOG_INFO},
        {"warning", LOG_WARNING}, {"4", LOG_WARNING},
        {"error", LOG_ERROR},     {"5", LOG_ERROR},
        {"fatal", LOG_FATAL},     {"6", LOG_FATAL},
        {"trace", LOG_TRACE}
    };

    std::string value;
    if (!cfg.getValue(section, key, value, 0U, 2048U, ""))
        return false;
    if (value.empty()) {
        level = defaultLevel;
        return true;
    }

    const auto it = levels.find(CUtils::ToLower(value));
    if (it == levels.end()) {
        CLog::logError("Configuration error: %s.%s has an invalid level (%s), expected trace, debug, info, warning, error, fatal, none or 0-6",
            section.c_str(), key.c_str(), value.c_str());
        return false;
    }

    level = it->second;
    return true;
}
