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

#include "DTGProtocolHandler.h"

CDTGProtocolHandler::CDTGProtocolHandler(const std::string& module, const std::string& address4, const std::string& address6) :
m_module(module),
m_socket(address4, address6, 0U, 0U)
{
}

bool CDTGProtocolHandler::open(const std::vector<CIPAddress>& addresses, unsigned int port, IP_SELECTION selection)
{
	if (!m_socket.openWithIPv4Fallback(IPV6_SOURCE_PREFER_PUBLIC))
		return false;

	const auto address = m_socket.selectAddress(addresses, selection);
	if (!address.isValid()) {
		m_socket.close();
		return false;
	}

	m_server = CIPEndpoint(address, port);
	return true;
}

CDTGProtocolHandler::ReadResult CDTGProtocolHandler::read(CDTGPacket& packet)
{
	unsigned char buffer[256U];
	CIPEndpoint sender;
	const int length = m_socket.read(buffer, sizeof(buffer), sender);
	if (length <= 0)
		return ReadResult::Idle;

	if (sender != m_server || !packet.setData(buffer, length, m_module))
		return ReadResult::Ignored;

	return ReadResult::Packet;
}

bool CDTGProtocolHandler::write(const CDTGPacket& packet)
{
	return packet.getLength() != 0U && m_socket.write(packet.getData(), packet.getLength(), m_server);
}
