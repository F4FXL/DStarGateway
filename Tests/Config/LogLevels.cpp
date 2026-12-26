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

#include "../../DStarGateway/DStarGatewayConfig.h"
#include <gtest/gtest.h>
#include <cstdlib>
#include <fstream>
#include <unistd.h>

namespace {
class GatewayLogConfig : public ::testing::Test {
protected:
	char path[64] = "/tmp/dstargateway-log-XXXXXX";
	TLog logging{};

	void SetUp() override
	{
		int fd = mkstemp(path);
		ASSERT_GE(fd, 0) << "The test needs a temporary gateway configuration file.";
		::close(fd);
	}

	void TearDown() override { ::unlink(path); }

	bool load(const std::string& settings)
	{
		std::ofstream file(path);
		file << "[Gateway]\ncallsign=F5ZEE\n[Repeater_1]\nenabled=true\ntype=hb\n" << settings;
		file.close();
		if (!file) {
			ADD_FAILURE() << "Could not write the log settings to " << path;
			return false;
		}

		CDStarGatewayConfig config(path);
		if (!config.load())
			return false;
		config.getLog(logging);
		return true;
	}
};

TEST_F(GatewayLogConfig, PiStarLogLevels)
{
	// Pi-Star distinguishes Message (2) from Info (3). Both map to LOG_INFO.
	const LOG_SEVERITY levels[] = {LOG_NONE, LOG_DEBUG, LOG_INFO, LOG_INFO, LOG_WARNING, LOG_ERROR, LOG_FATAL};
	const char* names[] = {"none", "debug", "info", "info", "warning", "error", "fatal"};

	// Read the file levels in reverse order to detect swapped or coupled settings.
	for (unsigned int display = 0U; display <= 6U; ++display) {
		const unsigned int file = 6U - display;
		ASSERT_TRUE(load("[Log]\nDisplayLevel=" + std::to_string(display) + "\nfileLevel=" + std::to_string(file) + "\n"))
			<< "The gateway should accept Pi-Star DisplayLevel=" << display << " and fileLevel=" << file << ".";
		EXPECT_EQ(levels[display], logging.displayLevel)
			<< "DisplayLevel=" << display << " should set the console level to " << names[display] << ".";
		EXPECT_EQ(levels[file], logging.fileLevel)
			<< "fileLevel=" << file << " should set the file level to " << names[file] << ".";
	}
}

TEST_F(GatewayLogConfig, KeepTextLogLevelsAndDefaults)
{
	ASSERT_TRUE(load("[Log]\nDisplayLevel=\n"))
		<< "An empty DisplayLevel and an omitted fileLevel should both be accepted.";
	EXPECT_EQ(LOG_INFO, logging.displayLevel) << "An empty DisplayLevel should default to info.";
	EXPECT_EQ(LOG_INFO, logging.fileLevel) << "An omitted fileLevel should default to info.";

	ASSERT_TRUE(load("[Log]\nDisplayLevel=TrAcE\nfileLevel=ERROR\n"))
		<< "Text log levels should remain case-insensitive.";
	EXPECT_EQ(LOG_TRACE, logging.displayLevel) << "TrAcE should still enable console tracing.";
	EXPECT_EQ(LOG_ERROR, logging.fileLevel) << "ERROR should select the error level for the log file.";

	ASSERT_TRUE(load("[Log]\nDisplayLevel=warning\nfileLevel=1\n"))
		<< "The two outputs should accept text and numeric levels in the same configuration.";
	EXPECT_EQ(LOG_WARNING, logging.displayLevel) << "fileLevel=1 should leave the console at warning.";
	EXPECT_EQ(LOG_DEBUG, logging.fileLevel) << "fileLevel=1 should enable debug logging to the file.";
}

TEST_F(GatewayLogConfig, RejectInvalidLogLevels)
{
	// Cover out-of-range numbers, a valid numeric prefix with trailing text and an unknown name.
	for (const std::string value : {"7", "-1", "2abc", "unknown"}) {
		EXPECT_FALSE(load("[Log]\nDisplayLevel=" + value + "\n"))
			<< "Invalid DisplayLevel='" << value << "' should fail configuration loading.";
		EXPECT_FALSE(load("[Log]\nfileLevel=" + value + "\n"))
			<< "Invalid fileLevel='" << value << "' should fail configuration loading.";
	}
}
}
