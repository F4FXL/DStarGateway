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

#include <ctime>
#include <string>
#include <vector>
#include <boost/algorithm/string.hpp>
#include <mutex>
#include <cassert>

#include "StringUtils.h"
#include "LogTarget.h"

class CLog
{
private:
    static std::vector<CLogTarget *> m_targets;
    static bool m_addedTargets;
    static std::recursive_mutex m_targetsMutex;
    static std::string m_prevMsg;
    static LOG_SEVERITY m_prevSeverity;
    static unsigned int m_prevMsgCount;
    static unsigned int m_repeatThreshold;

    static void writeLog(LOG_SEVERITY severity, std::string message);
    static void dispatch(const TLogEntry& entry);

public:
    static void addTarget(CLogTarget *target);
    static void finalise();
    static unsigned int &getRepeatThreshold();

    template <typename... Args>
    static void logTrace(const std::string &f, Args... args)
    {
        log(LOG_TRACE, f, args...);
    }

    template <typename... Args>
    static void logDebug(const std::string &f, Args... args)
    {
        log(LOG_DEBUG, f, args...);
    }

    template <typename... Args>
    static void logInfo(const std::string &f, Args... args)
    {
        log(LOG_INFO, f, args...);
    }

    template <typename... Args>
    static void logWarning(const std::string &f, Args... args)
    {
        log(LOG_WARNING, f, args...);
    }

    template <typename... Args>
    static void logError(const std::string &f, Args... args)
    {
        log(LOG_ERROR, f, args...);
    }

    template <typename... Args>
    static void logFatal(const std::string &f, Args... args)
    {
        log(LOG_FATAL, f, args...);
    }

    template <typename... Args>
    static void log(LOG_SEVERITY severity, const std::string &f, Args... args)
    {
        // Protect against concurrent access to log targets
        std::lock_guard lockTarget(m_targetsMutex);

        if (m_targets.empty())
            return;

        assert(severity != LOG_NONE);
        if constexpr (sizeof...(Args) == 0) {
            // Preserve escaped percent signs without passing arbitrary text to snprintf.
            writeLog(severity, boost::replace_all_copy(f, "%%", "%"));
        } else {
            writeLog(severity, CStringUtils::string_format(f, args...));
        }
    }
};
