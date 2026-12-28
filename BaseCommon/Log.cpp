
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

#include <utility>
#include <cassert>

#include "Log.h"
#include "LogConsoleTarget.h"

bool CLog::m_addedTargets(false);
std::recursive_mutex CLog::m_targetsMutex;
std::vector<CLogTarget *> CLog::m_targets = { new CLogConsoleTarget(LOG_DEBUG) };
std::string CLog::m_prevMsg = "";
LOG_SEVERITY CLog::m_prevSeverity = LOG_NONE;
unsigned int CLog::m_prevMsgCount = 0U;
unsigned int CLog::m_repeatThreshold = 2U;


void CLog::addTarget(CLogTarget* target)
{
    assert(target != nullptr);

    std::lock_guard lockTargets(m_targetsMutex);

    if(!m_addedTargets) {
        // It is the first time we add an external target, clear the default one(s)
        m_addedTargets = true;
        finalise();
    }

    m_targets.push_back(target);
}

void CLog::finalise()
{
    std::lock_guard lockTargets(m_targetsMutex);
    for(auto target : m_targets) {
        delete target;
    }

    m_targets.clear();
    m_prevMsg.clear();
    m_prevSeverity = LOG_NONE;
    m_prevMsgCount = 0;
}

unsigned int& CLog::getRepeatThreshold()
{
    return CLog::m_repeatThreshold;
}

void CLog::writeLog(LOG_SEVERITY severity, std::string message)
{
    // The historical prefix protected leading spaces from trimming.
    boost::trim_right_if(message, boost::is_any_of(" \t\r\n"));
    const bool repeated = severity == m_prevSeverity && message == m_prevMsg;
    if (repeated && m_repeatThreshold > 0U) {
        ++m_prevMsgCount;
        if (m_prevMsgCount >= m_repeatThreshold)
            return;
    }

    if (!repeated && m_repeatThreshold > 0U && m_prevMsgCount >= m_repeatThreshold) {
        // Keep the existing summary level and filtering rules.
        dispatch({std::chrono::system_clock::now(), severity,
                  CStringUtils::string_format("Previous message repeated %u times",
                                             m_prevMsgCount - m_repeatThreshold + 1U)});
        m_prevMsgCount = 0U;
    }

    TLogEntry entry{std::chrono::system_clock::now(), severity, std::move(message)};
    dispatch(entry);
    m_prevSeverity = severity;
    m_prevMsg = std::move(entry.message);
}

void CLog::dispatch(const TLogEntry& entry)
{
    for (auto target : m_targets) {
        if (entry.severity >= target->getLevel())
            target->printLog(entry);
    }
}
