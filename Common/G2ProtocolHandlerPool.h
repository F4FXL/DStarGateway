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

#pragma once

#include <list>
#include <string>
#include <vector>

#include "G2ProtocolHandler.h"

class CG2ProtocolHandlerPool
{
public:
    CG2ProtocolHandlerPool(unsigned short g2Port, const std::string& address = "0.0.0.0", const std::string& address6 = "");
    CG2ProtocolHandlerPool(unsigned short port4, unsigned short port6, const std::string& address4, const std::string& address6);
    ~CG2ProtocolHandlerPool();

    bool open();
    bool supports(const CIPAddress& address) const;
    void close();
    G2_TYPE read();
    CAMBEData * readAMBE();
    CHeaderData * readHeader();
    
    bool writeAMBE(const CAMBEData& data);
    bool writeHeader(const CHeaderData& header);

    bool traverseNat(const std::string& host, bool preferIPv6);

    void clock(unsigned int ms);

private:
    bool readPackets();
    enum class Lookup { Incoming, Outgoing, Exact };
    CG2ProtocolHandler* getHandler(const CIPEndpoint& peer, Lookup lookup);

    // A cached IRC route may send its header before the NAT probe arrives.
    struct OutgoingStream {
        OutgoingStream(const CHeaderData& original, const CIPEndpoint& target) :
            header(original), destination(target) { inactivity.start(); }

        CHeaderData header;
        CIPEndpoint destination;
        CTimer inactivity{1000U, CG2ProtocolHandler::INACTIVITY_SECONDS};
    };

    std::list<OutgoingStream> m_streams;
    std::list<OutgoingStream>::iterator findStream(const CIPEndpoint& peer, unsigned int id);

    CUDPReaderWriter m_socket;
    std::vector<CG2ProtocolHandler *> m_pool;
    CG2ProtocolHandler* m_current = nullptr;
};