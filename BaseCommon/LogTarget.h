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

#pragma once

#include <chrono>
#include <string>

#include "LogSeverity.h"

struct TLogEntry {
    std::chrono::system_clock::time_point timestamp;
    LOG_SEVERITY severity;
    std::string message;
};

class CLogTarget
{
public:
    CLogTarget(LOG_SEVERITY logLevel);
    virtual ~CLogTarget();
    void printLog(const TLogEntry& entry);
    LOG_SEVERITY getLevel() { return m_logLevel; }

protected:
    static std::string formatLogLine(const TLogEntry& entry);
    virtual void printLogInt(const TLogEntry& entry) = 0;

private:
    LOG_SEVERITY m_logLevel;
};