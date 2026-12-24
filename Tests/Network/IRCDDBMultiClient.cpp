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

#include "IRCDDBMultiClient.h"
#include <gtest/gtest.h>

namespace {
class RepeaterReply : public CIRCDDBMultiClient {
public:
	explicit RepeaterReply(const std::string& address) : CIRCDDBMultiClient({}), m_address(address) {}

	bool findRepeater(const std::string& repeater) override
	{
		m_repeater = repeater;
		return true;
	}

	IRCDDB_RESPONSE_TYPE getMessageType() override
	{
		return m_repeater.empty() ? IDRT_NONE : IDRT_REPEATER;
	}

	bool receiveRepeater(std::string& repeater, std::string& gateway, std::string& address) override
	{
		repeater = m_repeater;
		m_repeater.clear();
		gateway = m_address.empty() ? "" : "F5ZOW  G";
		address = m_address;
		return true;
	}

private:
	std::string m_address;
	std::string m_repeater;
};

TEST(IRCDDBMultiClient, KeepRepeaterAddressInEitherOrder)
{
	for (const char* ip : {"192.0.2.1", "2001:db8::1", ""}) {
		for (bool first : {true, false}) {
			SCOPED_TRACE(ip);
			SCOPED_TRACE(first);
			CIRCDDBMultiClient client({new RepeaterReply(first ? ip : ""), new RepeaterReply(first ? "" : ip)});
			ASSERT_TRUE(client.findRepeater("F5ZOW  B"));
			ASSERT_EQ(IDRT_REPEATER, client.getMessageType()) << "A negative reply still counts towards completion.";
			std::string repeater, gateway, address;
			ASSERT_TRUE(client.receiveRepeater(repeater, gateway, address));
			EXPECT_EQ("F5ZOW  B", repeater);
			EXPECT_EQ(*ip ? "F5ZOW  G" : "", gateway);
			EXPECT_EQ(ip, address);
			EXPECT_EQ(IDRT_NONE, client.getMessageType()) << "One query produces a single reply.";
		}
	}
}

TEST(IRCDDBMultiClient, PreserveUserRouteAndAllowMoves)
{
	CIRCDDBMultiClientQuery q("F4FXL   ", "", "", "", "", "", IDRT_USER);
	q.Update("F4FXL   ", "", "", "", "2026-12-24 13:00:00", "");
	q.Update("F4FXL   ", "F5ZOW  B", "F5ZOW  G", "2001:db8::1", "2026-12-24 12:00:00", "");
	q.Update("F4FXL   ", "", "", "", "", "");
	EXPECT_EQ("F5ZOW  B", q.getRepeater()) << "A missing address must not displace a usable route.";
	EXPECT_EQ("2001:db8::1", q.getAddress());
	q.Update("F4FXL   ", "F5ZEE  B", "F5ZEE  G", "192.0.2.2", "2026-12-24 12:01:00", "");
	q.Update("F4FXL   ", "F5ZOW  B", "F5ZOW  G", "2001:db8::1", "2026-12-24 12:00:00", "");
	EXPECT_EQ("F5ZEE  B", q.getRepeater()) << "An older route cannot undo a move.";
	EXPECT_EQ("F5ZEE  G", q.getGateway());
	EXPECT_EQ("192.0.2.2", q.getAddress());
}
}
