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

#include "LogTarget.h"
#include <ctime>

CLogTarget::CLogTarget(LOG_SEVERITY logLevel) :
m_logLevel(logLevel)
{

}

CLogTarget::~CLogTarget()
{

}

void CLogTarget::printLog(const TLogEntry& entry)
{
    printLogInt(entry);
}

std::string CLogTarget::formatLogLine(const TLogEntry& entry)
{
    const char* level = "       ";
    switch (entry.severity) {
    case LOG_TRACE:   level = "TRACE  "; break;
    case LOG_DEBUG:   level = "DEBUG  "; break;
    case LOG_INFO:    level = "INFO   "; break;
    case LOG_WARNING: level = "WARNING"; break;
    case LOG_ERROR:   level = "ERROR  "; break;
    case LOG_FATAL:   level = "FATAL  "; break;
    default: break;
    }

    const auto seconds = std::chrono::system_clock::to_time_t(entry.timestamp);
    std::tm utc{};
    gmtime_r(&seconds, &utc);
    char timestamp[32];
    std::strftime(timestamp, sizeof(timestamp), "[%Y-%m-%d %T] [", &utc);
    std::string line(timestamp);
    line.append(level).append("]");
    if (!entry.message.empty())
        line.append(" ").append(entry.message);
    line.push_back('\n');
    return line;
}
