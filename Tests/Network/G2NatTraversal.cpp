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

#include "G2ProtocolHandlerPool.h"
#include "G2Destination.h"
#include <gtest/gtest.h>
#include <memory>

namespace {
class G2NatTraversal : public ::testing::TestWithParam<bool> {
protected:
    const std::string host = GetParam() ? "::1" : "127.0.0.1";
    const CIPAddress ip{host};
    const CIPEndpoint peer = CG2Destination::fromAddress(ip);
    CUDPReaderWriter standard{host, peer.getPort()}, mapped{host, 0U}, other{host, 0U};
    std::unique_ptr<CG2ProtocolHandlerPool> pool;
    CIPEndpoint local;
    CHeaderData header;
    CAMBEData voice;

    void SetUp() override
    {
        if (!standard.open())
            GTEST_SKIP() << "The loopback G2 port is unavailable on " << host;
        ASSERT_TRUE(mapped.open() && other.open()) << "Reserve two separate translated ports.";
        CUDPReaderWriter reserve(host, 0U);
        ASSERT_TRUE(reserve.open()) << "Reserve a separate gateway port.";
        local = CIPEndpoint(ip, reserve.getPort());
        reserve.close();
        pool = std::make_unique<CG2ProtocolHandlerPool>(local.getPort(),
            GetParam() ? "" : host, GetParam() ? host : "");
        ASSERT_TRUE(pool->open()) << "Open the G2 pool on " << host;
        header.setDestination(peer);
        header.setId(42U);
        header.setMyCall1("F4FXL   ");
        voice.setDestination(peer);
        voice.setId(42U);
        voice.setSeq(1U);
    }

    void probe(CUDPReaderWriter& socket)
    {
        const unsigned char zero = 0U;
        ASSERT_TRUE(socket.write(&zero, 1U, local)) << "Send a NAT probe from the simulated peer.";
        EXPECT_EQ(GT_NONE, pool->read()) << "A NAT probe must not become a voice frame.";
    }

    void expectPacket(CUDPReaderWriter& socket, int size, unsigned int id = 42U)
    {
        CIPEndpoint sender;
        unsigned char raw[64]{};
        ASSERT_EQ(size, socket.read(raw, sizeof(raw), sender)) << "Unexpected datagram on port " << socket.getPort();
        if (size == 0)
            return;
        EXPECT_EQ(local, sender) << "Keep the gateway source port.";
        EXPECT_EQ(id, raw[12] * 256U + raw[13]) << "Keep the stream ID.";
        if (size == 56) {
            EXPECT_EQ("F4FXL   ", std::string(reinterpret_cast<char*>(raw + 42), 8))
                << "Keep the original MYCALL in every header copy.";
        }
    }

    void expectHeader(CUDPReaderWriter& socket, unsigned int id = 42U)
    {
        for (int i = 0; i < 5; ++i)
            ASSERT_NO_FATAL_FAILURE(expectPacket(socket, 56, id)) << "Deliver the usual five G2 headers.";
    }
};

TEST_P(G2NatTraversal, IncompleteFramesDoNotSelectAPort)
{
    unsigned char raw[56U]{};
    ASSERT_EQ(56U, header.getG2Data(raw, sizeof(raw), true)) << "Prepare a valid header.";
    ASSERT_TRUE(other.write(raw, 55U, local)) << "Omit the last byte of the header.";
    raw[14] = 0U; // Voice frame.
    ASSERT_TRUE(other.write(raw, 26U, local)) << "Send less than the minimum voice length.";
    ASSERT_EQ(GT_NONE, pool->read()) << "Neither incomplete datagram should reach the decoder.";

    probe(mapped);
    ASSERT_TRUE(pool->writeHeader(header)) << "The valid probe must remain the only mapping.";
    expectHeader(mapped);
    expectPacket(standard, 0);
    expectPacket(other, 0);
}

TEST_P(G2NatTraversal, SendProbeToFamilyDefault)
{
    ASSERT_TRUE(pool->traverseNat(host, !GetParam())) << "Use the resolved family even if preference is opposite.";
    unsigned char raw[2]{0xff, 0xff};
    CIPEndpoint origin;
    ASSERT_EQ(standard.read(raw, sizeof(raw), origin), 1) << "The probe should reach the family-specific G2 port.";
    EXPECT_EQ(raw[0], 0U) << "Keep the single zero byte used by NAT traversal.";
    EXPECT_EQ(origin, local) << "Use the listening socket as the probe source.";
    EXPECT_EQ(standard.read(raw, sizeof(raw), origin), 0) << "Send just one probe per request.";
}

TEST_P(G2NatTraversal, LateProbeRestoresHeaderBeforeVoice)
{
    ASSERT_TRUE(pool->writeHeader(header)) << "Send the initial header immediately.";
    expectHeader(standard);
    ASSERT_TRUE(pool->writeAMBE(voice)) << "Send early voice without waiting for IRC.";
    expectPacket(standard, 27);
    probe(mapped);
    expectPacket(mapped, 0);
    header.setMyCall1("CHANGED ");
    ASSERT_TRUE(pool->writeAMBE(voice)) << "Switch the active stream after the NAT probe.";
    expectHeader(mapped);
    expectPacket(mapped, 27);
    probe(mapped);
    ASSERT_TRUE(pool->writeAMBE(voice)) << "Repeated probes must not repeat the header.";
    expectPacket(mapped, 27);
    expectPacket(standard, 0);
}

TEST_P(G2NatTraversal, NewStreamUsesUniqueMapping)
{
    ASSERT_TRUE(pool->writeHeader(header)) << "Create an unconfirmed default-port entry.";
    expectHeader(standard);
    probe(mapped);
    header.setId(43U);
    ASSERT_TRUE(pool->writeHeader(header)) << "A new stream should use the learned port immediately.";
    expectHeader(mapped, 43U);
    ASSERT_TRUE(pool->writeAMBE(voice)) << "The first stream still needs its own header.";
    expectHeader(mapped);
    expectPacket(mapped, 27);
    expectPacket(standard, 0);
}

TEST_P(G2NatTraversal, ConfirmedDefaultAndExplicitPortsWin)
{
    probe(mapped);
    probe(standard);
    ASSERT_TRUE(pool->writeHeader(header)) << "Prefer a confirmed exact match.";
    expectHeader(standard);
    voice.setDestination(CIPEndpoint(ip, other.getPort()));
    ASSERT_TRUE(pool->writeAMBE(voice)) << "Never replace an explicit non-default port.";
    expectPacket(other, 27);
    expectPacket(mapped, 0);
}

TEST_P(G2NatTraversal, OtherFamilyStandardPortIsExplicit)
{
    CUDPReaderWriter explicitPeer(host, GetParam() ? 40000U : 9011U);
    if (!explicitPeer.open())
        GTEST_SKIP() << "The non-default test port is already in use.";
    probe(mapped);
    voice.setDestination(CIPEndpoint(ip, explicitPeer.getPort()));
    ASSERT_TRUE(pool->writeAMBE(voice)) << "An explicit destination must override a learned port.";
    expectPacket(explicitPeer, 27);
    expectPacket(mapped, 0);
}

TEST_P(G2NatTraversal, AmbiguousAddressKeepsDefault)
{
    probe(mapped);
    probe(other);
    ASSERT_TRUE(pool->writeHeader(header)) << "Two translated ports cannot identify the intended peer.";
    expectHeader(standard);
    expectPacket(mapped, 0);
    expectPacket(other, 0);
}

TEST_P(G2NatTraversal, EndAndTimeoutDiscardCachedHeaders)
{
    ASSERT_TRUE(pool->writeHeader(header)) << "Open the first stream.";
    expectHeader(standard);
    voice.setEnd(true);
    ASSERT_TRUE(pool->writeAMBE(voice)) << "Close the first stream.";
    expectPacket(standard, 27);
    header.setId(43U);
    ASSERT_TRUE(pool->writeHeader(header)) << "Open a second stream.";
    expectHeader(standard, 43U);
    probe(mapped);
    voice.setEnd(false);
    ASSERT_TRUE(pool->writeAMBE(voice)) << "An ended stream must not replay its old header.";
    expectPacket(mapped, 27);
    pool->clock(31000U);
    probe(other);
    voice.setId(43U);
    ASSERT_TRUE(pool->writeAMBE(voice)) << "An expired stream must not replay its old header.";
    expectPacket(other, 27, 43U);
}

TEST_P(G2NatTraversal, EstablishedStreamKeepsItsPort)
{
    probe(mapped);
    ASSERT_TRUE(pool->writeHeader(header)) << "Start on the only learned port.";
    expectHeader(mapped);
    probe(other);
    ASSERT_TRUE(pool->writeAMBE(voice)) << "Keep the original port when another peer appears.";
    expectPacket(mapped, 27);
    voice.setEnd(true);
    ASSERT_TRUE(pool->writeAMBE(voice)) << "Deliver the end marker to the same peer.";
    expectPacket(mapped, 27);
    expectPacket(other, 0);
    expectPacket(standard, 0);
    ASSERT_TRUE(pool->writeHeader(header)) << "Reusing the ID starts a fresh route selection.";
    expectHeader(standard);
}

TEST_P(G2NatTraversal, ProbeBeforeEndDoesNotStartANewStream)
{
    ASSERT_TRUE(pool->writeHeader(header)) << "Start on the default port.";
    expectHeader(standard);
    probe(mapped);
    voice.setEnd(true);
    ASSERT_TRUE(pool->writeAMBE(voice)) << "End on the port that received the header.";
    expectPacket(standard, 27);
    expectPacket(mapped, 0);
}

INSTANTIATE_TEST_SUITE_P(Loopback, G2NatTraversal, ::testing::Bool());
}
