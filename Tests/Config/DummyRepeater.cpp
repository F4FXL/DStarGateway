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

#include "../../DStarGateway/RepeaterProtocolHandlerFactory.h"
#include "RepeaterHandler.h"
#include <gtest/gtest.h>
#include <cstdlib>
#include <fstream>
#include <unistd.h>

namespace {
class DummyRepeater : public ::testing::Test {
protected:
	char path[64] = "/tmp/dstargateway-dummy-XXXXXX";
	CRepeaterProtocolHandlerFactory factory;

	void SetUp() override
	{
		CRepeaterHandler::initialise(2U);
		int fd = mkstemp(path);
		ASSERT_GE(fd, 0) << "The test needs a temporary gateway configuration file.";
		::close(fd);
	}

	void TearDown() override
	{
		CRepeaterHandler::finalise();
		auto* handler = factory.getDummyProtocolHandler();
		if (handler != nullptr) {
			handler->close();
			delete handler;
		}
		::unlink(path);
	}

	void add(const TRepeater& module, IRepeaterProtocolHandler* handler)
	{
		CRepeaterHandler::add(module.callsign, module.band, module.address, module.port, module.hwType,
			"", false, RECONNECT_NEVER, false, 0.0, 0.0, 0.0, 0.0, 0.0, 0.0,
			"", "", "", handler, 0U, 0U, 0U);
	}
};

TEST_F(DummyRepeater, RegisterTwoModulesWithoutAController)
{
	std::ofstream file(path);
	file << "[General]\nCallsign=F5ZEE\nIcomAddress=::1\nHBAddress=::1\n"
	        "[Repeater 1]\nEnabled=1\nBand=B\nType=Dummy\n"
	        "[Repeater_2]\nenabled=true\nband=C\ntype=dUmMy\naddress=192.0.2.83\nport=20012\n";
	file.close();
	ASSERT_TRUE(file) << "The two dummy sections should be written to " << path;

	CDStarGatewayConfig config(path);
	ASSERT_TRUE(config.load()) << "IPv6 controller bindings must not restrict IPv4 dummy modules.";
	ASSERT_EQ(2U, config.getRepeaterCount()) << "Both Pi-Star and legacy dummy sections should load.";
	TGateway gateway{};
	config.getGateway(gateway);
	for (unsigned int i = 0U; i < 2U; ++i) {
		TRepeater module{};
		config.getRepeater(i, module);
		ASSERT_EQ(HW_DUMMY, module.hwType) << "Module " << i + 1U << " should recognize Dummy regardless of case.";
		EXPECT_EQ(i == 0U ? "127.0.0.1" : "192.0.2.83", module.address)
			<< "Module " << i + 1U << " should default to loopback or keep its explicit address.";
		EXPECT_EQ(20011U + i, module.port) << "Module " << i + 1U << " should retain its port for D-RATS.";
		auto* handler = factory.getRepeaterProtocolHandler(module.hwType, gateway, module.address, module.port);
		ASSERT_NE(nullptr, handler) << "The factory must return a handler for module " << i + 1U << ".";
		EXPECT_EQ(factory.getDummyProtocolHandler(), handler) << "Both dummy modules should share one handler.";
		add(module, handler);
	}
	EXPECT_NE(nullptr, CRepeaterHandler::findDVRepeater("F5ZEE  B")) << "The first dummy module should be registered.";
	EXPECT_NE(nullptr, CRepeaterHandler::findDVRepeater("F5ZEE  C")) << "The second dummy module should be registered.";
	EXPECT_EQ(nullptr, factory.getIcomProtocolHandler()) << "Dummy modules must not open an Icom controller.";
	EXPECT_EQ(nullptr, factory.getHBProtocolHandler()) << "Dummy modules must not open a Homebrew controller.";
}

TEST_F(DummyRepeater, RejectInvalidAddress)
{
	std::ofstream file(path);
	file << "[Gateway]\ncallsign=F5ZEE\n[Repeater_1]\nenabled=1\ntype=dummy\naddress=invalid\n";
	file.close();
	ASSERT_TRUE(file) << "The invalid address should be written to " << path;
	CDStarGatewayConfig config(path);
	EXPECT_FALSE(config.load()) << "Registration still requires a valid IP literal for a dummy module.";
}
}
