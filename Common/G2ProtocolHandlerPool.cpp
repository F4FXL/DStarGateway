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

#include <cassert>

#include "Log.h"
#include "G2ProtocolHandlerPool.h"

const unsigned int G2_BUFFER_LENGTH = 255U;

CG2ProtocolHandlerPool::CG2ProtocolHandlerPool(unsigned short port, const std::string& address, const std::string& address6) :
m_socket(address, address6, port)
{
    assert(port > 0U);
    m_index = m_pool.end();
}

CG2ProtocolHandlerPool::~CG2ProtocolHandlerPool()
{

}

bool CG2ProtocolHandlerPool::open()
{
    return m_socket.openWithIPv4Fallback();
}

void CG2ProtocolHandlerPool::close()
{
    for(auto handler : m_pool) {
        delete handler;
    }
    m_pool.clear();
    m_index = m_pool.end();
    m_socket.close();
}

G2_TYPE CG2ProtocolHandlerPool::read()
{
    bool res = true;
    while(res)
        res = readPackets();

    if(m_index == m_pool.end())
        m_index = m_pool.begin();

    while(m_index != m_pool.end()) {
        if((*m_index)->getType() != GT_NONE) {
            return (*m_index)->getType();
        }
        m_index++;
    }

    return GT_NONE;
}

CAMBEData * CG2ProtocolHandlerPool::readAMBE()
{
    if(m_index == m_pool.end() || (*m_index)->getType() != GT_AMBE)
        return nullptr;

    return (*m_index)->readAMBE();
}

CHeaderData * CG2ProtocolHandlerPool::readHeader()
{
    if(m_index == m_pool.end() || (*m_index)->getType() != GT_HEADER)
        return nullptr;

    return (*m_index)->readHeader();
}

bool CG2ProtocolHandlerPool::readPackets()
{
	unsigned char buffer[G2_BUFFER_LENGTH];
    CIPEndpoint addr;

	// No more data?
	int length = m_socket.read(buffer, G2_BUFFER_LENGTH, addr);
    // Do not create an IPv4 G2 session from an IPv6 sender.
    if(length <= 0 || !addr.getAddress().isIPv4()) return false;

	if(length == 1 && buffer[0] == 0U) {
		CLog::logDebug("G2 Nat traversal packet received");
	}

    return getHandler(addr, true)->setBuffer(buffer, length);
}

void CG2ProtocolHandlerPool::traverseNat(const std::string& address)
{
	unsigned char buffer = 0x00U;
	
	in_addr addr = CUDPReaderWriter::lookup(address);

	CLog::logInfo("G2 Punching hole to %s", address.c_str());

	m_socket.write(&buffer, 1U, addr, G2_DV_PORT);
}

bool CG2ProtocolHandlerPool::writeHeader(const CHeaderData& header)
{
    const auto& peer = header.getDestination();
    return peer.getAddress().isValid() && getHandler(peer, false)->writeHeader(header);
}

bool CG2ProtocolHandlerPool::writeAMBE(const CAMBEData& data)
{
    const auto& peer = data.getDestination();
    return peer.getAddress().isValid() && getHandler(peer, false)->writeAMBE(data);
}

CG2ProtocolHandler* CG2ProtocolHandlerPool::getHandler(const CIPEndpoint& peer, bool incoming)
{
    // Prefer an exact match. Only outgoing traffic may reuse a learned NAT port.
    CG2ProtocolHandler* fallback = nullptr;
    for (auto* handler : m_pool) {
        const auto& candidate = handler->getDestination();
        if (candidate == peer)
            return handler;
        if (!incoming && !fallback && candidate.getAddress() == peer.getAddress())
            fallback = handler;
    }
    if (fallback)
        return fallback;

    auto* handler = new CG2ProtocolHandler(&m_socket, peer, G2_BUFFER_LENGTH);
    m_pool.push_back(handler);
    m_index = m_pool.end();
    CLog::logTrace("new %s G2 %s G2 Count %zu", incoming ? "incoming" : "outgoing",
                   peer.toString().c_str(), m_pool.size());
    return handler;
}

void CG2ProtocolHandlerPool::clock(unsigned int ms)
{
    for(auto it = m_pool.begin(); it != m_pool.end();) {
        (*it)->clock(ms);
        if((*it)->isInactive()) {
            delete (*it);
            it = m_pool.erase(it);
            m_index = m_pool.end();
        }
        else {
            it++;
        }
    }
}