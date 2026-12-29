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

#include "AMBEData.h"
#include "DDData.h"
#include "DStarDefines.h"
#include "HeaderData.h"
#include <gtest/gtest.h>
#include <array>

namespace {
const CIPEndpoint peer(CIPAddress("192.0.2.1"), 40000U);

class FrameLengths : public ::testing::Test {
protected:
	std::array<unsigned char, 101U> buffer;
	unsigned char* data = buffer.data();

	template<class Writer, class Reader>
	void check(const char* format, unsigned int size, Writer write, Reader read)
	{
		SCOPED_TRACE(format);
		buffer.fill(0xAAU);
		const auto original = buffer;
		EXPECT_EQ(0U, write(size - 1U)) << "Reject an undersized output buffer.";
		EXPECT_EQ(original, buffer) << "Do not write a partial packet.";
		ASSERT_EQ(size, write(size)) << "An exact fit must succeed.";
		EXPECT_EQ(0xAAU, buffer[size]) << "Leave the byte following the packet untouched.";
		EXPECT_FALSE(read(0U)) << "An empty datagram cannot contain a frame.";
		EXPECT_FALSE(read(size - 1U)) << "Reject a truncated frame.";
		EXPECT_TRUE(read(size)) << "Accept the complete frame.";
	}
};

TEST_F(FrameLengths, Headers)
{
	CHeaderData header;
	check("Icom", 58U, [&](unsigned int n) { return header.getIcomRepeaterData(data, n, true); },
	                   [&](unsigned int n) { return header.setIcomRepeaterData(data, n, true, peer); });
	check("Homebrew", 49U, [&](unsigned int n) { return header.getHBRepeaterData(data, n, true); },
	                       [&](unsigned int n) { return header.setHBRepeaterData(data, n, true, peer); });
	check("G2", 56U, [&](unsigned int n) { return header.getG2Data(data, n, true); },
	                 [&](unsigned int n) { return header.setG2Data(data, n, true, peer); });
	check("DExtra", 56U, [&](unsigned int n) { return header.getDExtraData(data, n, true); },
	                     [&](unsigned int n) { return header.setDExtraData(data, n, true, peer, 30001U); });
	check("DPlus", 58U, [&](unsigned int n) { return header.getDPlusData(data, n, true); },
	                    [&](unsigned int n) { return header.setDPlusData(data, n, true, peer, 20001U); });
	check("Radio without CRC", 39U, [&](unsigned int n) { return header.getData(data, n, false); },
	                               [&](unsigned int n) { return header.setData(data, n, false); });
	check("Radio with CRC", 41U, [&](unsigned int n) { return header.getData(data, n, true); },
	                            [&](unsigned int n) { return header.setData(data, n, true); });
}

TEST_F(FrameLengths, Voice)
{
	CAMBEData voice;
	unsigned char payload[DV_FRAME_LENGTH_BYTES] = {};
	voice.setData(payload, sizeof(payload));
	check("Icom", 29U, [&](unsigned int n) { return voice.getIcomRepeaterData(data, n); },
	                   [&](unsigned int n) { return voice.setIcomRepeaterData(data, n, peer); });
	check("Homebrew", 21U, [&](unsigned int n) { return voice.getHBRepeaterData(data, n); },
	                       [&](unsigned int n) { return voice.setHBRepeaterData(data, n, peer); });
	check("G2", 27U, [&](unsigned int n) { return voice.getG2Data(data, n); },
	                 [&](unsigned int n) { return voice.setG2Data(data, n, peer); });
	check("DExtra", 27U, [&](unsigned int n) { return voice.getDExtraData(data, n); },
	                     [&](unsigned int n) { return voice.setDExtraData(data, n, peer, 30001U); });
	check("DPlus", 29U, [&](unsigned int n) { return voice.getDPlusData(data, n); },
	                    [&](unsigned int n) { return voice.setDPlusData(data, n, peer, 20001U); });
	voice.setEnd(true);
	check("DPlus end", 32U, [&](unsigned int n) { return voice.getDPlusData(data, n); },
	                        [&](unsigned int n) { return voice.setDPlusData(data, n, peer, 20001U); });
}

TEST_F(FrameLengths, EmbeddedHeaders)
{
	CAMBEData voice;
	unsigned char payload[DV_FRAME_LENGTH_BYTES] = {};
	voice.setData(payload, sizeof(payload));
	voice.setText("12345678901234567890extra text beyond the message");
	check("DCS", 100U, [&](unsigned int n) { return voice.getDCSData(data, n); },
	                   [&](unsigned int n) { return voice.setDCSData(data, n, peer, 30051U); });
	EXPECT_EQ(0U, data[84]) << "The slow data message occupies only bytes 64 to 83.";
	check("CCS", 100U, [&](unsigned int n) { return voice.getCCSData(data, n); },
	                   [&](unsigned int n) { return voice.setCCSData(data, n, peer, 30062U); });
	EXPECT_EQ(0x36U, data[93]) << "Keep the CCS marker separate from the text.";

	CHeaderData header;
	header.setId(123U);
	header.setDCSData(data, 99U, peer, 30051U);
	header.setCCSData(data, 99U, peer, 30062U);
	EXPECT_EQ(123U, header.getId()) << "Void decoders must leave the previous header intact.";
	buffer.fill(0xAAU);
	const auto original = buffer;
	header.getDCSData(data, 99U);
	header.getCCSData(data, 99U);
	EXPECT_EQ(original, buffer) << "Void encoders must not modify a short buffer.";
}

TEST_F(FrameLengths, RawData)
{
	CAMBEData voice;
	buffer.fill(0xAAU);
	voice.setData(data, DV_FRAME_LENGTH_BYTES);
	buffer.fill(0U);
	voice.setData(data, DV_FRAME_LENGTH_BYTES - 1U);
	EXPECT_EQ(0U, voice.getData(data, DV_FRAME_LENGTH_BYTES - 1U)) << "Reject a short voice destination.";
	EXPECT_EQ(0U, data[0]) << "A rejected copy must leave the output unchanged.";
	ASSERT_EQ(DV_FRAME_LENGTH_BYTES, voice.getData(data, DV_FRAME_LENGTH_BYTES));
	EXPECT_EQ(0xAAU, data[0]) << "A short source must not replace the previous voice payload.";

	CHeaderData header;
	EXPECT_FALSE(header.setDVTOOLData(data, RADIO_HEADER_LENGTH_BYTES - 1U, true))
		<< "A DVTOOL header needs both checksum bytes.";
	EXPECT_FALSE(header.setG2Data(nullptr, 56U, true, peer)) << "Reject a missing header buffer.";
	EXPECT_EQ(0U, voice.getDPlusData(nullptr, 32U)) << "Reject a missing voice buffer.";
}

TEST_F(FrameLengths, DigitalData)
{
	CDDData frame;
	unsigned char ethernet[16] = {};
	frame.setEthernetFrame(ethernet, sizeof(ethernet));
	check("Icom DD", 76U, [&](unsigned int n) { return frame.getIcomRepeaterData(data, n); },
	                     [&](unsigned int n) { return frame.setIcomRepeaterData(data, n, peer); });
	check("Homebrew DD", 60U, [&](unsigned int n) { return frame.getHBRepeaterData(data, n); },
	                         [&](unsigned int n) { return frame.setHBRepeaterData(data, n, peer); });
}
}
