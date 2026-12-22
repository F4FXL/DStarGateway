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
#include <cstring>
#include "Log.h"
#include "NetUtils.h"
#include "G2ProtocolHandlerPool.h"

const unsigned int G2_BUFFER_LENGTH = 255U;

CG2ProtocolHandlerPool::CG2ProtocolHandlerPool(unsigned short port, const std::string& address, const std::string& address6) :
m_socket(address, address6, port)
{
    assert(port > 0U);
}

CG2ProtocolHandlerPool::~CG2ProtocolHandlerPool()
{
    close();
}

bool CG2ProtocolHandlerPool::supports(const CIPAddress& address) const
{
    if (!CNetUtils::isUsableDestination(address))
        return false;
    return (address.isIPv4() && m_socket.isIPv4Open()) || (address.isIPv6() && m_socket.isIPv6Open());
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
    m_current = nullptr;
    m_socket.close();
}

G2_TYPE CG2ProtocolHandlerPool::read()
{
    // Keep an unread frame until its consumer takes it, even if another
    // peer is earlier in the pool or a write creates a new handler.
    if (m_current != nullptr && m_current->getType() != GT_NONE)
        return m_current->getType();

    m_current = nullptr;
    while (readPackets()) {
        // Skip NAT probes and incomplete frames.
    }
    return m_current != nullptr ? m_current->getType() : GT_NONE;
}

CAMBEData* CG2ProtocolHandlerPool::readAMBE()
{
    return m_current != nullptr ? m_current->readAMBE() : nullptr;
}

CHeaderData* CG2ProtocolHandlerPool::readHeader()
{
    return m_current != nullptr ? m_current->readHeader() : nullptr;
}

bool CG2ProtocolHandlerPool::readPackets()
{
	unsigned char buffer[G2_BUFFER_LENGTH];
    CIPEndpoint addr;

	// No more data?
	int length = m_socket.read(buffer, G2_BUFFER_LENGTH, addr);
    if (length <= 0)
        return false;

    if (length == 1 && buffer[0] == 0U) {
        // Remember the mapped port without passing the probe to the DSVT decoder.
        getHandler(addr, true);
        return true;
    }

    // Only create a session once the entire header or voice frame is present.
    if (length < 27 || std::memcmp(buffer, "DSVT", 4U) != 0)
        return true;
    if ((buffer[14] & 0x80U) != 0U && length < 56)
        return true;

    m_current = getHandler(addr, true);
    return m_current->setBuffer(buffer, length);
}

bool CG2ProtocolHandlerPool::traverseNat(const std::string& host, bool preferIPv6)
{
    // An IRC prefix can contain a literal or a hostname. Only use open sockets.
    const auto candidates = CIPAddress::resolve(host);
    const auto destination = CNetUtils::selectAddress(candidates, m_socket.isIPv4Open(), m_socket.isIPv6Open(), preferIPv6);
    if (!destination.isValid())
        return false;

    const unsigned char probe = 0U;
    return m_socket.write(&probe, 1U, CIPEndpoint(destination, G2_DV_PORT));
}

bool CG2ProtocolHandlerPool::writeHeader(const CHeaderData& header)
{
    const auto& peer = header.getDestination();
    return peer.getPort() != 0U && supports(peer.getAddress()) && getHandler(peer, false)->writeHeader(header);
}

bool CG2ProtocolHandlerPool::writeAMBE(const CAMBEData& data)
{
    const auto& peer = data.getDestination();
    return peer.getPort() != 0U && supports(peer.getAddress()) && getHandler(peer, false)->writeAMBE(data);
}

CG2ProtocolHandler* CG2ProtocolHandlerPool::getHandler(const CIPEndpoint& peer, bool incoming)
{
    // Prefer an exact match. Only outgoing traffic may reuse a learned NAT port.
    CG2ProtocolHandler* fallback = nullptr;
    bool ambiguous = false;
    for (auto* handler : m_pool) {
        const auto& candidate = handler->getDestination();
        if (candidate == peer) {
            if (incoming)
                handler->markReceived();
            return handler;
        }
        if (!incoming && peer.getPort() == G2_DV_PORT && handler->hasReceived() &&
            candidate.getAddress() == peer.getAddress()) {
            ambiguous = fallback != nullptr;
            fallback = handler;
        }
    }
    if (fallback && !ambiguous)
        return fallback;

    auto* handler = new CG2ProtocolHandler(&m_socket, peer, G2_BUFFER_LENGTH);
    if (incoming)
        handler->markReceived();
    m_pool.push_back(handler);
    CLog::logTrace("new %s G2 %s G2 Count %zu", incoming ? "incoming" : "outgoing",
                   peer.toString().c_str(), m_pool.size());
    return handler;
}

void CG2ProtocolHandlerPool::clock(unsigned int ms)
{
    for(auto it = m_pool.begin(); it != m_pool.end();) {
        (*it)->clock(ms);
        if((*it)->isInactive()) {
            if (m_current == *it)
                m_current = nullptr;
            delete (*it);
            it = m_pool.erase(it);
        }
        else {
            it++;
        }
    }
}