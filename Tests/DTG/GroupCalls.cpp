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

#include "CallsignList.h"
#include "DExtraHandler.h"
#include "DTGHandler.h"
#include "DTGProtocolHandlerPool.h"
#include "UDPReaderWriter.h"
#include "DummyRepeaterProtocolHandler.h"
#include "RepeaterHandler.h"
#include <gtest/gtest.h>
#include <algorithm>
#include <cstdlib>
#include <memory>
#include <unistd.h>
#include <string>
#include <vector>

namespace {
const std::string module = "F5ZEE  C";
const CIPAddress loopback("127.0.0.1");
const unsigned char audio[] = {0U, 1U, 2U, 3U, 4U, 5U, 6U, 7U, 8U, 0x55U, 0x2DU, 0x16U};

TEST(DTGAddressing, NumericURCall)
{
	for (const auto* call : {"208     ", "     208", "  208   ", "00000123", "4000", "4010", "4011", "9990"})
		EXPECT_TRUE(CDTGHandler::isGroupCall(call)) << "Accept a padded TG or numeric server command: " << call;
	for (const auto* call : {"", "        ", "20 8    ", "123456789", "208A    ", "2227030P", "F4FXL   ", "/F5ZOW B", "CQCQCQ  ", "       U", "       E"})
		EXPECT_FALSE(CDTGHandler::isGroupCall(call)) << "Keep non-numeric destinations out of DTG: " << call;
}

class DTGGroupCalls : public ::testing::Test {
protected:
	struct Controller : CDummyRepeaterProtocolHandler {
		std::vector<CHeaderData> headers;
		std::vector<CAMBEData> frames;
		bool writeHeader(CHeaderData& h) override { headers.push_back(h); return true; }
		bool writeAMBE(CAMBEData& f) override { frames.push_back(f); return true; }
	} controller;
	CRepeaterHandler* repeater = nullptr;
	CUDPReaderWriter server{"127.0.0.1", 0U};
	CIPEndpoint client;
	unsigned char buffer[256U]{};
	CDTGProtocolHandlerPool dtgPool{"127.0.0.1", "", IPS_IPV4};
	CCacheManager cache;
	CDExtraProtocolHandler incoming{0U, "127.0.0.1"};
	std::unique_ptr<CDExtraProtocolHandlerPool> pool;

	void SetUp() override
	{
		setupModule(HW_HOMEBREW);
	}

	void setupModule(HW_TYPE type)
	{
		CRepeaterHandler::initialise(2U);
		CRepeaterHandler::setLocalAddress("127.0.0.1");
		// Put the Icom module at index 1 to exercise its non-zero ID offset.
		if (type == HW_ICOM)
			CRepeaterHandler::add("F5ZEE", "B", "127.0.0.1", 20012U, HW_DUMMY,
				"", false, RECONNECT_NEVER, false, 0.0, 0.0, 0.0, 0.0, 0.0, 0.0, "", "", "", &controller, 0U, 0U, 0U);
		CRepeaterHandler::add("F5ZEE", "C", "127.0.0.1", 20011U, type,
			"", false, RECONNECT_NEVER, false, 0.0, 0.0, 0.0, 0.0, 0.0, 0.0, "", "", "", &controller, 0U, 0U, 0U);
		repeater = CRepeaterHandler::findDVRepeater(module);
		ASSERT_NE(nullptr, repeater) << "The simulated DV module should be registered.";
		ASSERT_TRUE(server.open()) << "The DTG server needs a local UDP port.";
		const TDTG network{"TEST", "127.0.0.1", server.getPort(), "TestPassword"};
		CDTGHandler::setDTGProtocolHandlerPool(&dtgPool);
		repeater->setDTG(network, GT_REPEATER, "test");
		CDTGHandler::startup();
		CRepeaterHandler::startup();
		ASSERT_EQ(29, server.read(buffer, sizeof(buffer), client)) << "Expect CONNECT for module C.";
	}

	void TearDown() override
	{
		CDTGHandler::setWhiteList(nullptr);
		CDTGHandler::setBlackList(nullptr);
		CDExtraHandler::finalise();
		CRepeaterHandler::finalise();
		CDTGHandler::finalise();
		CRepeaterHandler::setLocalAddress("0.0.0.0");
	}

	void login()
	{
		const unsigned char challenge[] = "DTG\x02" "F5ZEE  C0123456789abcdef";
		const unsigned char ack[] = "DTG\x04" "F5ZEE  C";
		ASSERT_TRUE(server.write(challenge, sizeof(challenge) - 1U, client));
		CDTGHandler::clock(1U);
		ASSERT_EQ(44, server.read(buffer, sizeof(buffer), client)) << "Expect AUTH before ACK.";
		ASSERT_TRUE(server.write(ack, sizeof(ack) - 1U, client));
		CDTGHandler::clock(1U);
		ASSERT_EQ(244, server.read(buffer, sizeof(buffer), client)) << "Drain INFO before checking voice packets.";
	}

	void header(const std::string& your, const std::string& rpt2 = "F5ZEE  G", unsigned char flag = 0x40U)
	{
		CHeaderData rf;
		rf.setId(0x1234U);
		rf.setFlags(flag, 1U, 2U);
		rf.setRepeaters(module, rpt2);
		rf.setMyCall1("KC3FRA");
		rf.setMyCall2("TEST");
		rf.setYourCall(your);
		repeater->processRepeater(rf);
	}

	void frame(unsigned int seq, bool end)
	{
		CAMBEData data;
		data.setId(0x1234U);
		data.setSeq(seq);
		data.setEnd(end);
		data.setData(audio, sizeof(audio));
		repeater->processRepeater(data);
	}

	void voice(unsigned int id, unsigned int seq, bool end = false, const std::string& your = "208")
	{
		CHeaderData h;
		h.setId(id);
		h.setFlags(0x40U, 1U, 2U);
		h.setRepeaters("F5ZOW  B", "F5ZOW  G");
		h.setMyCall1("KC3FRA");
		h.setMyCall2("TEST");
		h.setYourCall(your);
		CAMBEData data;
		data.setId(id);
		data.setSeq(seq);
		data.setEnd(end);
		data.setData(audio, sizeof(audio));
		CDTGPacket packet;
		ASSERT_TRUE(packet.setVoice(module, h, data));
		ASSERT_TRUE(server.write(packet.getData(), packet.getLength(), client));
		CDTGHandler::clock(1U);
	}

	void checkVoice(const std::string& your, unsigned int seq, bool end)
	{
		CIPEndpoint sender;
		ASSERT_EQ(68, server.read(buffer, sizeof(buffer), sender)) << "Every RF frame needs one DTG VOICE packet.";
		EXPECT_EQ(client, sender) << "Reuse the authenticated session endpoint.";
		CDTGPacket packet;
		ASSERT_TRUE(packet.setData(buffer, 68U, module));
		CHeaderData rf;
		CAMBEData data;
		ASSERT_TRUE(packet.getVoice(rf, data));
		EXPECT_EQ(your, rf.getYourCall()) << "Preserve the exact URCALL alignment in every packet.";
		EXPECT_EQ("KC3FRA  ", rf.getMyCall1());
		EXPECT_EQ("TEST", rf.getMyCall2());
		EXPECT_EQ(module, rf.getRptCall1());
		EXPECT_EQ("F5ZEE  G", rf.getRptCall2());
		EXPECT_EQ(0x40U, rf.getFlag1());
		EXPECT_EQ(0x1234U, data.getId());
		EXPECT_EQ(seq, data.getSeq());
		EXPECT_EQ(end, data.isEnd());
		EXPECT_TRUE(std::equal(audio, audio + sizeof(audio), buffer + 56U)) << "Preserve voice and slow data.";
	}

	void attachLinks(CUDPReaderWriter& dongle, CUDPReaderWriter& reflector)
	{
		CDExtraHandler::initialise(2U, cache);
		CDExtraHandler::setCallsign("F5ZEE  G");
		CDExtraHandler::setMaxDongles(1U);
		ASSERT_TRUE(incoming.open());
		CDExtraHandler::setDExtraProtocolIncoming(&incoming);
		ASSERT_TRUE(dongle.open());
		CPollData poll;
		const unsigned char request[] = "F4FXL   \x01";
		ASSERT_TRUE(poll.setDExtraData(request, 9U, CIPEndpoint(loopback, dongle.getPort()), incoming.getPort()));
		CDExtraHandler::process(poll);
		CIPEndpoint sender;
		ASSERT_EQ(9, dongle.read(buffer, sizeof(buffer), sender)) << "The incoming dongle must be connected.";

		ASSERT_TRUE(reflector.open());
		CUDPReaderWriter probe("127.0.0.1", 0U);
		ASSERT_TRUE(probe.open());
		const auto port = probe.getPort();
		probe.close();
		pool = std::make_unique<CDExtraProtocolHandlerPool>(port - 1U, "127.0.0.1", "");
		CDExtraHandler::setDExtraProtocolHandlerPool(pool.get());
		unsigned int local = 0U;
		const CIPEndpoint peer(loopback, reflector.getPort());
		CDExtraHandler::link(repeater, module, "XRF999 A", peer, local);
		ASSERT_EQ(port, local);
		for (unsigned int i = 0U; i < 2U; ++i)
			ASSERT_EQ(11, reflector.read(buffer, sizeof(buffer), sender)) << "Drain the outgoing link requests.";
		CConnectData ack(module, "XRF999 A", CT_ACK, sender);
		CConnectData reply;
		const auto length = ack.getDExtraData(buffer, sizeof(buffer));
		ASSERT_TRUE(reply.setDExtraData(buffer, length, peer, local));
		CDExtraHandler::process(reply);
	}
};

TEST_F(DTGGroupCalls, IsolateDTGAndPreserveBothLinks)
{
	CUDPReaderWriter dongle("127.0.0.1", 0U), reflector("127.0.0.1", 0U);
	ASSERT_NO_FATAL_FAILURE(attachLinks(dongle, reflector));
	CIPEndpoint sender;
	header("208");
	ASSERT_NO_FATAL_FAILURE(login());
	frame(0U, true);
	EXPECT_EQ(0, server.read(buffer, sizeof(buffer), sender)) << "Login during a PTT must not start a partial call.";

	header("     208");
	frame(0U, false);
	ASSERT_NO_FATAL_FAILURE(checkVoice("     208", 0U, false));
	header("9990"); // A repeated header with the same stream ID cannot change the destination.
	frame(1U, true);
	ASSERT_NO_FATAL_FAILURE(checkVoice("     208", 1U, true));
	EXPECT_EQ(0, dongle.read(buffer, sizeof(buffer), sender)) << "No DTG header or audio on incoming DExtra links.";
	EXPECT_EQ(0, reflector.read(buffer, sizeof(buffer), sender)) << "No DTG header or audio on outgoing DExtra links.";

	header("CQCQCQ");
	frame(0U, true);
	EXPECT_EQ(0, server.read(buffer, sizeof(buffer), sender)) << "CQCQCQ must never select the previous TG.";
	for (auto* link : {&dongle, &reflector}) {
		for (unsigned int i = 0U; i < 5U; ++i)
			EXPECT_EQ(56, link->read(buffer, sizeof(buffer), sender)) << "CQCQCQ should still reach both DExtra links.";
		EXPECT_EQ(27, link->read(buffer, sizeof(buffer), sender)) << "Normal DExtra audio should resume immediately.";
	}
}

TEST_F(DTGGroupCalls, ServiceCodesAndLocalTraffic)
{
	ASSERT_NO_FATAL_FAILURE(login());
	for (const auto* service : {"4000    ", "4010    ", "4011    ", "9990    "}) {
		header(service);
		frame(0U, true);
		ASSERT_NO_FATAL_FAILURE(checkVoice(service, 0U, true));
	}
	header("208", "        ");
	frame(0U, true);
	header("208", "F5ZEE  G", ACK_FLAG);
	frame(0U, true);
	header("F4FXL");
	frame(0U, true);
	CIPEndpoint sender;
	EXPECT_EQ(0, server.read(buffer, sizeof(buffer), sender)) << "Local calls, control replies and callsigns stay off DTG.";
}

TEST_F(DTGGroupCalls, RadioWatchdogReleasesStream)
{
	ASSERT_NO_FATAL_FAILURE(login());
	header("208");
	frame(0U, false);
	ASSERT_NO_FATAL_FAILURE(checkVoice("208     ", 0U, false));
	CRepeaterHandler::clock(REPEATER_TIMEOUT * 1000U);
	CAMBEData late;
	late.setId(0x1234U);
	late.setDestination(CIPEndpoint(loopback, 20011U));
	EXPECT_EQ(nullptr, CRepeaterHandler::findDVRepeater(late, false)) << "Drop late frames after a missing end packet.";
	header("222");
	frame(0U, true);
	ASSERT_NO_FATAL_FAILURE(checkVoice("222     ", 0U, true));
}

TEST_F(DTGGroupCalls, ReloginDuringTransmission)
{
	ASSERT_NO_FATAL_FAILURE(login());
	header("208");
	frame(0U, false);
	ASSERT_NO_FATAL_FAILURE(checkVoice("208     ", 0U, false));
	const unsigned char expired[] = "DTG\x05" "F5ZEE  C\x03";
	ASSERT_TRUE(server.write(expired, sizeof(expired) - 1U, client));
	CDTGHandler::clock(1U);
	ASSERT_EQ(29, server.read(buffer, sizeof(buffer), client)) << "The master requested a new login.";
	ASSERT_NO_FATAL_FAILURE(login());
	frame(1U, true);
	CIPEndpoint sender;
	EXPECT_EQ(0, server.read(buffer, sizeof(buffer), sender)) << "A new session must not reuse a previous header.";
	header("222");
	frame(0U, true);
	ASSERT_NO_FATAL_FAILURE(checkVoice("222     ", 0U, true));
}

TEST_F(DTGGroupCalls, LateEntryAndServiceReply)
{
	voice(23U, 5U);
	EXPECT_TRUE(controller.frames.empty()) << "Ignore VOICE before login.";
	ASSERT_NO_FATAL_FAILURE(login());
	voice(23U, 6U, true);
	EXPECT_TRUE(controller.headers.empty()) << "A lone end frame must not key the repeater.";

	voice(24U, 19U);
	ASSERT_EQ(1U, controller.headers.size()) << "Join without waiting for sequence zero.";
	const auto& h = controller.headers.front();
	EXPECT_EQ("F5ZEE  G", h.getRptCall1());
	EXPECT_EQ(module, h.getRptCall2());
	EXPECT_EQ("KC3FRA  ", h.getMyCall1());
	EXPECT_EQ("TEST", h.getMyCall2());
	EXPECT_EQ("208     ", h.getYourCall());
	EXPECT_EQ(0x40U, h.getFlag1());
	EXPECT_EQ(1U, h.getFlag2());
	EXPECT_EQ(2U, h.getFlag3());
	const auto id = h.getId();
	ASSERT_NE(0U, id);
	voice(24U, 20U);
	voice(24U, 0U);
	voice(24U, 1U, true);
	ASSERT_EQ(2U, controller.headers.size()) << "Repeat the Homebrew header at sync.";
	EXPECT_EQ(id, controller.headers.back().getId());
	ASSERT_EQ(4U, controller.frames.size());
	EXPECT_EQ(19U, controller.frames.front().getSeq());
	for (const auto& data : controller.frames) {
		EXPECT_EQ(id, data.getId());
		unsigned char dv[DV_FRAME_LENGTH_BYTES];
		data.getData(dv, sizeof(dv));
		EXPECT_TRUE(std::equal(audio, audio + sizeof(audio), dv)) << "Keep AMBE and slow data intact.";
	}
	EXPECT_TRUE(controller.frames.back().isEnd());

	voice(25U, 0U, false, "CQCQCQ");
	ASSERT_EQ(3U, controller.headers.size()) << "Server announcements need no numeric URCALL.";
	EXPECT_EQ("CQCQCQ  ", controller.headers.back().getYourCall());
	voice(25U, 1U, true, "CQCQCQ");
}

TEST_F(DTGGroupCalls, IncomingDTGStaysOffReflectorLinks)
{
	ASSERT_NO_FATAL_FAILURE(login());
	CUDPReaderWriter dongle("127.0.0.1", 0U), reflector("127.0.0.1", 0U);
	ASSERT_NO_FATAL_FAILURE(attachLinks(dongle, reflector));
	voice(10U, 0U);
	ASSERT_EQ(1U, controller.headers.size());
	voice(11U, 0U);
	voice(11U, 1U, true);
	voice(10U, 1U, true);
	EXPECT_EQ(1U, controller.headers.size());
	EXPECT_EQ(2U, controller.frames.size()) << "Reject a second simultaneous DTG stream.";
	CIPEndpoint sender;
	EXPECT_EQ(0, dongle.read(buffer, sizeof(buffer), sender)) << "No DTG audio on incoming links.";
	EXPECT_EQ(0, reflector.read(buffer, sizeof(buffer), sender)) << "No DTG audio on outgoing links.";
	EXPECT_EQ(0, server.read(buffer, sizeof(buffer), sender)) << "Do not echo received audio to DTG.";
}

TEST_F(DTGGroupCalls, PreserveControllerHandlingOfOverlappingNetworks)
{
	ASSERT_NO_FATAL_FAILURE(login());
	CHeaderData reflector;
	reflector.setId(42U);
	ASSERT_TRUE(repeater->process(reflector, DIR_OUTGOING, AS_DCS));
	voice(10U, 5U);
	ASSERT_EQ(2U, controller.headers.size()) << "An active reflector must not suppress a DTG header.";
	EXPECT_EQ("208     ", controller.headers.back().getYourCall());

	CHeaderData g2;
	g2.setId(43U);
	ASSERT_TRUE(repeater->process(g2, DIR_INCOMING, AS_G2)) << "DTG must not reserve the module against G2.";
	CAMBEData end;
	end.setEnd(true);
	end.setId(42U);
	EXPECT_TRUE(repeater->process(end, DIR_OUTGOING, AS_DCS));
	end.setId(43U);
	EXPECT_TRUE(repeater->process(end, DIR_INCOMING, AS_G2));
	voice(10U, 6U, true);
	ASSERT_EQ(4U, controller.frames.size()) << "Pass all three streams to the controller.";
	EXPECT_EQ(42U, controller.frames[1].getId());
	EXPECT_EQ(43U, controller.frames[2].getId());
	EXPECT_EQ(controller.headers[1].getId(), controller.frames.back().getId());
}

TEST_F(DTGGroupCalls, LostEndAndDisconnect)
{
	ASSERT_NO_FATAL_FAILURE(login());
	voice(10U, 20U);
	CDTGHandler::clock(1999U);
	ASSERT_EQ(1U, controller.frames.size());
	CDTGHandler::clock(1U);
	ASSERT_EQ(2U, controller.frames.size()) << "Close a silent DTG stream after two seconds.";
	EXPECT_TRUE(controller.frames.back().isEnd());
	EXPECT_EQ(0U, controller.frames.back().getSeq()) << "Roll over after frame 20.";
	EXPECT_EQ(controller.frames.front().getId(), controller.frames.back().getId());

	voice(11U, 3U);
	ASSERT_EQ(2U, controller.headers.size()) << "Timeout must allow another DTG stream.";
	const unsigned char bye[] = "DTG\x07" "F5ZEE  C";
	ASSERT_TRUE(server.write(bye, sizeof(bye) - 1U, client));
	CDTGHandler::clock(1U);
	ASSERT_EQ(4U, controller.frames.size());
	EXPECT_TRUE(controller.frames.back().isEnd()) << "Disconnect must close the RF stream immediately.";
}

TEST_F(DTGGroupCalls, CollectiveShutdownClosesVoice)
{
	ASSERT_NO_FATAL_FAILURE(login());
	voice(10U, 8U);
	ASSERT_EQ(1U, controller.frames.size());

	// Queue the acknowledgement so unlink() can finish without a second thread.
	const unsigned char ack[] = "DTG\x08" "F5ZEE  C";
	ASSERT_TRUE(server.write(ack, sizeof(ack) - 1U, client));
	CDTGHandler::unlink();
	ASSERT_EQ(2U, controller.frames.size()) << "Finish incoming voice before destroying the repeater.";
	EXPECT_TRUE(controller.frames.back().isEnd());
	EXPECT_EQ(controller.frames.front().getId(), controller.frames.back().getId());
	CIPEndpoint sender;
	ASSERT_EQ(12, server.read(buffer, sizeof(buffer), sender));
	EXPECT_EQ(client, sender);
	EXPECT_EQ(DTG_DISCONNECT, buffer[3U]);
	CDTGHandler::unlink();
	EXPECT_EQ(0, server.read(buffer, sizeof(buffer), sender)) << "An acknowledged module must not disconnect twice.";
}

TEST_F(DTGGroupCalls, LocalRFHasPriority)
{
	ASSERT_NO_FATAL_FAILURE(login());
	voice(10U, 0U);
	header("208");
	ASSERT_EQ(2U, controller.frames.size());
	EXPECT_TRUE(controller.frames.back().isEnd()) << "End DTG reception when local RF starts.";
	voice(10U, 1U);
	voice(10U, 2U, true);
	EXPECT_EQ(2U, controller.frames.size()) << "Local RF must remain uninterrupted.";
	frame(0U, true);
	ASSERT_NO_FATAL_FAILURE(checkVoice("208     ", 0U, true));
	voice(11U, 0U);
	EXPECT_EQ(2U, controller.headers.size()) << "Allow reception again after PTT release.";
}

TEST_F(DTGGroupCalls, NetworkAccessControl)
{
	ASSERT_NO_FATAL_FAILURE(login());
	CCallsignList empty("unused");
	CDTGHandler::setWhiteList(&empty);
	voice(51U, 0U);
	EXPECT_TRUE(controller.headers.empty()) << "Reject callers missing from the configured whitelist.";
	EXPECT_TRUE(controller.frames.empty());
	CDTGHandler::setWhiteList(nullptr);
	voice(52U, 1U);
	EXPECT_EQ(1U, controller.headers.size()) << "A rejected caller must not start a DTG stream.";
}

TEST_F(DTGGroupCalls, BlackListOverridesWhiteList)
{
	ASSERT_NO_FATAL_FAILURE(login());
	char path[] = "/tmp/dgw-dtg-list-XXXXXX";
	const int fd = mkstemp(path);
	ASSERT_GE(fd, 0);
	const char call[] = "KC3FRA  ";
	const auto written = write(fd, call, sizeof(call) - 1U);
	close(fd);
	CCallsignList list(path);
	const bool loaded = list.load();
	unlink(path);
	ASSERT_EQ(8, written);
	ASSERT_TRUE(loaded);
	ASSERT_TRUE(list.isInList(call));

	CDTGHandler::setWhiteList(&list);
	CDTGHandler::setBlackList(&list);
	voice(53U, 8U);
	voice(53U, 0U);
	voice(53U, 1U, true);
	EXPECT_TRUE(controller.headers.empty()) << "A blacklisted caller cannot enter at sync or mid-stream.";
	EXPECT_TRUE(controller.frames.empty());

	CDTGHandler::setBlackList(nullptr);
	voice(54U, 5U);
	voice(54U, 6U, true);
	EXPECT_EQ(1U, controller.headers.size()) << "Accept a whitelisted caller in late entry.";
	EXPECT_EQ(2U, controller.frames.size());
	CDTGHandler::setWhiteList(nullptr);
}

class DTGIcom : public DTGGroupCalls {
protected:
	void SetUp() override
	{
		ASSERT_NO_FATAL_FAILURE(setupModule(HW_ICOM));
	}
};

TEST_F(DTGIcom, NoDuplicateHeaderAndConsistentId)
{
	ASSERT_NO_FATAL_FAILURE(login());
	voice(10U, 20U);
	voice(10U, 0U);
	voice(10U, 1U, true);
	ASSERT_EQ(1U, controller.headers.size()) << "Only Homebrew needs a duplicate at sync.";
	ASSERT_EQ(3U, controller.frames.size()) << "Match the original ID before applying the Icom offset.";
	for (const auto& data : controller.frames)
		EXPECT_EQ(controller.headers.front().getId(), data.getId());
	EXPECT_TRUE(controller.frames.back().isEnd());
}
}
