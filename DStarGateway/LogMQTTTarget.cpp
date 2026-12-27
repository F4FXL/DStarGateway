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

#include "LogMQTTTarget.h"

#ifdef USE_MQTT
#include "StringUtils.h"
#include <chrono>
#include <ctime>
#include <utility>

CLogMQTTTarget::CLogMQTTTarget(LOG_SEVERITY logLevel, CMQTTConnection& connection) :
CLogTarget(logLevel),
m_connection(connection)
{
}

void CLogMQTTTarget::printLogInt(const TLogEntry& entry)
{
    char level;
    switch (entry.severity) {
    case LOG_TRACE:   level = 'T'; break;
    case LOG_DEBUG:   level = 'D'; break;
    case LOG_INFO:    level = 'I'; break;
    case LOG_WARNING: level = 'W'; break;
    case LOG_ERROR:   level = 'E'; break;
    case LOG_FATAL:   level = 'F'; break;
    default: return;
    }

    const auto seconds = std::chrono::floor<std::chrono::seconds>(entry.timestamp);
    const auto millis = std::chrono::duration_cast<std::chrono::milliseconds>(entry.timestamp - seconds);
    const auto time = std::chrono::system_clock::to_time_t(seconds);
    std::tm utc{};
    gmtime_r(&time, &utc);
    char timestamp[32];
    std::strftime(timestamp, sizeof(timestamp), "%Y-%m-%d %T", &utc);
    std::string line = CStringUtils::string_format("%c: %s.%03u ", level, timestamp,
                                                 static_cast<unsigned int>(millis.count()));
    line.append(entry.message);
    m_connection.publish("log", std::move(line));
}
#endif
