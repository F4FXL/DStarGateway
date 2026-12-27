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

#include <gtest/gtest.h>
#include <cstdlib>
#include <fstream>
#include <unistd.h>

#include "Log.h"
#include "LogConsoleTarget.h"
#include "LogFileTarget.h"
#include "FakeLogTarget.h"

class LogEntryTest : public ::testing::Test {
protected:
    unsigned int previousThreshold = CLog::getRepeatThreshold();

    void TearDown() override
    {
        CLog::finalise();
        CLog::getRepeatThreshold() = previousThreshold;
    }
};

TEST_F(LogEntryTest, TargetsReceiveTheSameUnprefixedEntry)
{
    auto* console = new CFakeLogTarget(LOG_TRACE);
    auto* errors = new CFakeLogTarget(LOG_ERROR);
    CLog::addTarget(console);
    CLog::addTarget(errors);
    CLog::getRepeatThreshold() = 1U;

    CLog::logInfo("  %s %d%%  \r\n", "Progress", 50);
    CLog::logError("  Progress 50%%");

    ASSERT_EQ(2U, console->m_entries.size()) << "A severity change must not count as a duplicate.";
    ASSERT_EQ(1U, errors->m_entries.size()) << "The error target must filter out the info entry.";
    EXPECT_EQ(LOG_ERROR, errors->m_entries[0].severity) << "Targets need the original severity.";
    EXPECT_EQ("  Progress 50%", errors->m_entries[0].message)
        << "Keep indentation and expand arguments without adding a prefix or newline.";
    EXPECT_EQ(console->m_entries[1].timestamp, errors->m_entries[0].timestamp)
        << "All targets must receive the same timestamp for a given message.";
}

TEST_F(LogEntryTest, NoArgumentsPreservesTextAndEscapedPercentSigns)
{
    auto* target = new CFakeLogTarget(LOG_INFO);
    CLog::addTarget(target);
    const std::string message = "Progress 50%, target 100%%, literal %s";
    CLog::logInfo(message);

    ASSERT_EQ(1U, target->m_entries.size()) << "A message without arguments should be logged once.";
    EXPECT_EQ("Progress 50%, target 100%, literal %s", target->m_entries[0].message)
        << "Only escaped percent signs should be expanded when no arguments are supplied.";
}

TEST_F(LogEntryTest, RepeatSummaryIsAnEntry)
{
    auto* target = new CFakeLogTarget(LOG_INFO);
    CLog::addTarget(target);
    CLog::getRepeatThreshold() = 1U;
    CLog::logInfo("Repeated\n");
    CLog::logInfo("Repeated");
    CLog::logWarning("Next");

    ASSERT_EQ(3U, target->m_entries.size()) << "Expect the original message, a summary and the next message.";
    EXPECT_EQ("Previous message repeated 1 times", target->m_entries[1].message)
        << "The summary must be available to targets without text decorations.";
    EXPECT_EQ(LOG_WARNING, target->m_entries[1].severity)
        << "The historical summary uses the severity of the message ending the sequence.";
    EXPECT_EQ("Next", target->m_entries[2].message) << "The summary must precede the new message.";
}

TEST_F(LogEntryTest, ConsoleAndFileKeepTheirHistoricalFormat)
{
    char path[] = "/tmp/dstargateway-log-XXXXXX";
    ASSERT_NE(nullptr, mkdtemp(path)) << "The file target needs a private log directory.";
    const std::string filename = std::string(path) + "/gateway.log";
    const auto timestamp = std::chrono::system_clock::from_time_t(0) + std::chrono::milliseconds(987);
    const TLogEntry entry{timestamp, LOG_INFO, "  Progress 50%"};
    const TLogEntry empty{timestamp, LOG_WARNING, ""};
    const std::string expected = "[1970-01-01 00:00:00] [INFO   ]   Progress 50%\n"
                                 "[1970-01-01 00:00:00] [WARNING]\n";

    CLogConsoleTarget console(LOG_TRACE);
    testing::internal::CaptureStdout();
    console.printLog(entry);
    console.printLog(empty);
    EXPECT_EQ(expected, testing::internal::GetCapturedStdout())
        << "Console output must keep UTC seconds, padded levels and one newline per entry.";
    {
        CLogFileTarget file(LOG_TRACE, path, "gateway", false);
        file.printLog(entry);
        file.printLog(empty);
    }
    std::ifstream input(filename);
    const std::string contents{std::istreambuf_iterator<char>(input), std::istreambuf_iterator<char>()};
    EXPECT_EQ(expected, contents) << "The log file must use the same format as the console.";
    unlink(filename.c_str());
    rmdir(path);
}
