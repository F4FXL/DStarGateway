/*
 *   Copyright (C) 2006-2014 by Jonathan Naylor G4KLX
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

#include "UDPReaderWriter.h"
#include "AsioAddress.h"
#include "Log.h"

#include <boost/asio/ip/udp.hpp>
#include <boost/asio/ip/v6_only.hpp>
#include <cstring>

using boost::asio::ip::udp;
using boost::system::error_code;

class CUDPReaderWriter::CImpl {
public:
	CImpl(const std::string& address, unsigned int port) :
		local(address.empty() ? "0.0.0.0" : address), requestedPort(port) {}

	bool bindSocket(const CIPAddress& address, uint16_t port)
	{
		udp::endpoint endpoint(CAsioAddress::toNative(address), port);
		auto& socket = address.isIPv6() ? v6 : v4;
		error_code ec;
		socket.open(endpoint.protocol(), ec);
		if (!ec && address.isIPv6())
			socket.set_option(boost::asio::ip::v6_only(true), ec);
		if (!ec && port != 0U)
			socket.set_option(udp::socket::reuse_address(true), ec);
		if (!ec)
			socket.bind(endpoint, ec);
		if (!ec)
			socket.non_blocking(true, ec);
		if (!ec)
			boundPort = socket.local_endpoint(ec).port();
		if (ec) {
			CLog::logError("Cannot open UDP socket on %s: %s",
				CIPEndpoint(address, port).toString().c_str(), ec.message().c_str());
			return false;
		}
		return true;
	}

	int receive(unsigned char* buffer, unsigned int length, udp::endpoint& sender, bool ipv4Only)
	{
		if (!v4.is_open() && (ipv4Only || !v6.is_open()))
			return -1;
		// Alternate the first socket after each packet to avoid starvation.
		for (unsigned int i = 0; i < (ipv4Only ? 1U : 2U); ++i) {
			bool useV6 = !ipv4Only && (v6First != (i != 0U));
			auto& socket = useV6 ? v6 : v4;
			if (!socket.is_open())
				continue;
			error_code ec;
			auto size = socket.receive_from(boost::asio::buffer(buffer, length), sender, 0, ec);
			if (ec == boost::asio::error::would_block || ec == boost::asio::error::try_again)
				continue;
			if (ec) {
				CLog::logError("UDP receive on port %u failed: %s", boundPort, ec.message().c_str());
				return -1;
			}
			v6First = !useV6;
			return size == 0U ? -1 : static_cast<int>(size);
		}
		return 0;
	}

	bool send(const unsigned char* buffer, unsigned int length, const udp::endpoint& endpoint)
	{
		auto& socket = endpoint.address().is_v6() ? v6 : v4;
		if (!socket.is_open())
			return false;
		error_code ec;
		auto size = socket.send_to(boost::asio::buffer(buffer, length), endpoint, 0, ec);
		if (ec)
			CLog::logError("UDP send on port %u failed: %s", boundPort, ec.message().c_str());
		return !ec && size == length;
	}

	boost::asio::io_context context;
	udp::socket v4{context};
	udp::socket v6{context};
	CIPAddress local;
	CIPAddress secondary;
	unsigned int requestedPort;
	unsigned int boundPort{0U};
	bool v6First{false};
};

CUDPReaderWriter::CUDPReaderWriter(const std::string& address, unsigned int port) :
	m_impl(std::make_unique<CImpl>(address, port))
{
}

CUDPReaderWriter::CUDPReaderWriter(const std::string& address4, const std::string& address6, unsigned int port) :
	CUDPReaderWriter(address4.empty() ? address6 : address4, port)
{
	if ((!address4.empty() && !m_impl->local.isIPv4()) ||
	    (address4.empty() && !m_impl->local.isIPv6())) {
		m_impl->local = CIPAddress();
	} else if (!address4.empty() && !address6.empty()) {
		m_impl->secondary = CIPAddress(address6);
		if (!m_impl->secondary.isIPv6())
			m_impl->local = CIPAddress();
	}
}

CUDPReaderWriter::CUDPReaderWriter() : CUDPReaderWriter("", 0U) {}
CUDPReaderWriter::~CUDPReaderWriter() = default;

bool CUDPReaderWriter::open()
{
	close();
	if (!m_impl->local.isValid() || m_impl->requestedPort > UINT16_MAX) {
		CLog::logError("Invalid local UDP address or port");
		return false;
	}
	if (m_impl->bindSocket(m_impl->local, m_impl->requestedPort) &&
	    (!m_impl->secondary.isValid() || m_impl->bindSocket(m_impl->secondary, m_impl->boundPort)))
		return true;
	close();
	return false;
}

bool CUDPReaderWriter::openDualStack(const CIPAddress& localIPv6)
{
	close();
	if (m_impl->local.isIPv4() && localIPv6.isIPv6() && m_impl->requestedPort <= UINT16_MAX &&
	    m_impl->bindSocket(m_impl->local, m_impl->requestedPort) &&
	    m_impl->bindSocket(localIPv6, m_impl->boundPort))
		return true;
	close();
	return false;
}

void CUDPReaderWriter::close()
{
	error_code ec;
	m_impl->v4.close(ec);
	m_impl->v6.close(ec);
	m_impl->boundPort = 0U;
	m_impl->v6First = false;
}

unsigned int CUDPReaderWriter::getPort() const
{
	return m_impl->boundPort ? m_impl->boundPort : m_impl->requestedPort;
}

int CUDPReaderWriter::read(unsigned char* buffer, unsigned int length, CIPEndpoint& sender)
{
	udp::endpoint peer;
	int size = m_impl->receive(buffer, length, peer, false);
	if (size > 0)
		sender = CIPEndpoint(CAsioAddress::fromNative(peer.address()), peer.port());
	return size;
}

bool CUDPReaderWriter::write(const unsigned char* buffer, unsigned int length, const CIPEndpoint& destination)
{
	if (!destination.getAddress().isValid())
		return false;
	return m_impl->send(buffer, length, udp::endpoint(
		CAsioAddress::toNative(destination.getAddress()), destination.getPort()));
}

in_addr CUDPReaderWriter::lookup(const std::string& hostname)
{
	for (const auto& address : CIPAddress::resolve(hostname)) {
		if (address.isIPv4())
			return in_addr{htonl(CAsioAddress::toNative(address).to_v4().to_uint())};
	}
	CLog::logWarning("Cannot find IPv4 address for host %s", hostname.c_str());
	return in_addr{INADDR_NONE};
}

int CUDPReaderWriter::read(unsigned char* buffer, unsigned int length, sockaddr_storage& addr)
{
	udp::endpoint peer;
	int size = m_impl->receive(buffer, length, peer, false);
	if (size > 0) {
		addr = {};
		std::memcpy(&addr, peer.data(), peer.size());
	}
	return size;
}

int CUDPReaderWriter::read(unsigned char* buffer, unsigned int length, in_addr& address, unsigned int& port)
{
	udp::endpoint peer;
	int size = m_impl->receive(buffer, length, peer, true);
	if (size > 0) {
		address.s_addr = htonl(peer.address().to_v4().to_uint());
		port = peer.port();
	}
	return size;
}

bool CUDPReaderWriter::write(const unsigned char* buffer, unsigned int length, const in_addr& address, unsigned int port)
{
	if (port > UINT16_MAX)
		return false;
	return m_impl->send(buffer, length, udp::endpoint(boost::asio::ip::address_v4(ntohl(address.s_addr)), port));
}

bool CUDPReaderWriter::write(const unsigned char* buffer, unsigned int length, const sockaddr_storage& addr)
{
	if (addr.ss_family != AF_INET && addr.ss_family != AF_INET6)
		return false;
	udp::endpoint peer(addr.ss_family == AF_INET6 ? udp::v6() : udp::v4(), 0);
	std::memcpy(peer.data(), &addr, peer.size());
	return m_impl->send(buffer, length, peer);
}
