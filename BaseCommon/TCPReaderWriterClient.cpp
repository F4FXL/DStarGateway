/*
 *   Copyright (C) 2010-2013 by Jonathan Naylor G4KLX
 *   Copyright (c) 2017 by Thomas A. Early N7TAE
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

#include "TCPReaderWriterClient.h"
#include "AsioAddress.h"
#include "IPEndpoint.h"
#include "NetUtils.h"
#include "Log.h"

#include <boost/asio/ip/tcp.hpp>
#include <boost/asio/read_until.hpp>
#include <boost/asio/write.hpp>
#include <algorithm>
#include <chrono>
#include <cstring>
#include <mutex>
#include <unistd.h>
#include <sys/socket.h>
#include <netinet/in.h>

namespace asio = boost::asio;
using asio::ip::tcp;
using boost::system::error_code;
using namespace std::chrono_literals;

class CTCPReaderWriterClient::CImpl {
public:
	// D-RATS can read and write an accepted connection from different threads.
	std::mutex ioMutex;
	asio::io_context context;
	tcp::socket socket{context};
	std::string host;
	unsigned int port{0U};
	CIPAddress local4, local6;
	bool preferIPv6{false};
	std::string pending;

	// One operation at a time. Drain cancellation before its buffers go out of scope.
	void wait(std::chrono::milliseconds timeout)
	{
		context.restart();
		if (timeout.count() == 0)
			context.poll();
		else
			context.run_for(timeout);
		if (!context.stopped()) {
			error_code ignored;
			socket.cancel(ignored);
			context.run();
		}
	}

	static int readResult(const error_code& ec, std::size_t count)
	{
		if (!ec)
			return static_cast<int>(count);
		if (ec == asio::error::operation_aborted)
			return 0;
		return ec == asio::error::eof ? -2 : -1;
	}

	bool connect(const CIPAddress& address, IPV6_SOURCE_PREFERENCE source)
	{
		const auto& local = address.isIPv6() ? local6 : local4;
		const tcp::endpoint peer(CAsioAddress::toNative(address), static_cast<unsigned short>(port));
		error_code ec;
		socket.open(peer.protocol(), ec);
		if (!ec && source == IPV6_SOURCE_PREFER_PUBLIC)
			CNetUtils::preferPublicIPv6(socket.native_handle(), local);
		if (!ec)
			socket.bind(tcp::endpoint(CAsioAddress::toNative(local), 0), ec);
		if (!ec) {
			socket.async_connect(peer, [&](const error_code& result) { ec = result; });
			wait(5s);
		}
		if (!ec)
			socket.set_option(tcp::no_delay(true), ec);
		if (!ec) {
			CLog::logInfo("TCP connected to %s", CIPEndpoint(address, port).toString().c_str());
			return true;
		}

		CLog::logWarning("TCP connection to %s failed: %s", CIPEndpoint(address, port).toString().c_str(), ec.message().c_str());
		socket.close(ec);
		return false;
	}
};

CTCPReaderWriterClient::CTCPReaderWriterClient() :
m_impl(new CImpl)
{
}

CTCPReaderWriterClient::CTCPReaderWriterClient(const std::string& address, unsigned int port, const std::string& localAddress) :
CTCPReaderWriterClient(address, port, localAddress.empty() ? "0.0.0.0" : localAddress, "", false)
{
}

CTCPReaderWriterClient::CTCPReaderWriterClient(const std::string& address, unsigned int port, const std::string& address4,
                                             const std::string& address6, bool preferIPv6) :
CTCPReaderWriterClient()
{
	m_impl->host = address;
	m_impl->port = port;
	m_impl->local4 = CIPAddress(address4);
	m_impl->local6 = CIPAddress(address6);
	m_impl->preferIPv6 = preferIPv6;
}

CTCPReaderWriterClient::CTCPReaderWriterClient(int fd) :
CTCPReaderWriterClient()
{
	if (fd < 0)
		return;
	sockaddr_storage local{};
	socklen_t size = sizeof(local);
	if (::getsockname(fd, reinterpret_cast<sockaddr*>(&local), &size) != 0 ||
	    (local.ss_family != AF_INET && local.ss_family != AF_INET6)) {
		::close(fd);
		return;
	}
	error_code ec;
	m_impl->socket.assign(local.ss_family == AF_INET6 ? tcp::v6() : tcp::v4(), fd, ec);
	if (ec)
		::close(fd);
}

CTCPReaderWriterClient::~CTCPReaderWriterClient() = default;

bool CTCPReaderWriterClient::open(const std::string& address, unsigned int port, const std::string& localAddress)
{
	close();
	m_impl->host = address;
	m_impl->port = port;
	m_impl->local4 = CIPAddress(localAddress.empty() ? "0.0.0.0" : localAddress);
	m_impl->local6 = CIPAddress();
	m_impl->preferIPv6 = false;
	return open();
}

bool CTCPReaderWriterClient::open(IPV6_SOURCE_PREFERENCE source)
{
	if (m_impl->socket.is_open())
		return true;
	if (m_impl->host.empty() || m_impl->port == 0U || m_impl->port > 65535U)
		return false;

	// Resolve again after a disconnect, including rotating APRS-IS hostnames.
	unsigned char flags = CNetUtils::bindFamilies(m_impl->local4, m_impl->local6);
	if (m_impl->preferIPv6)
		flags |= IPS_PREFER_IPV6;
	auto candidates = CIPAddress::resolve(m_impl->host);
	while (!candidates.empty()) {
		const auto address = CNetUtils::selectAddress(candidates, flags);
		if (!address.isValid())
			break;
		if (m_impl->connect(address, source))
			return true;
		candidates.erase(std::find(candidates.begin(), candidates.end(), address));
	}
	return false;
}

int CTCPReaderWriterClient::read(unsigned char* buffer, unsigned int length, unsigned int secs, unsigned int msecs)
{
	std::lock_guard<std::mutex> lock(m_impl->ioMutex);
	if (!m_impl->socket.is_open() || !buffer || !length)
		return -1;
	if (!m_impl->pending.empty()) {
		const auto count = std::min<std::size_t>(length, m_impl->pending.size());
		std::memcpy(buffer, m_impl->pending.data(), count);
		m_impl->pending.erase(0, count);
		return static_cast<int>(count);
	}

	int result = -1;
	m_impl->socket.async_read_some(asio::buffer(buffer, length), [&](const error_code& ec, std::size_t size) {
		result = CImpl::readResult(ec, size);
	});
	m_impl->wait(std::chrono::seconds(secs) + std::chrono::milliseconds(msecs));
	return result;
}

int CTCPReaderWriterClient::readLine(std::string& line, unsigned int secs)
{
	std::lock_guard<std::mutex> lock(m_impl->ioMutex);
	line.clear();
	if (!m_impl->socket.is_open())
		return -1;

	// Retain partial lines across timeouts and any following lines in the same TCP segment.
	int result = -1;
	asio::async_read_until(m_impl->socket, asio::dynamic_buffer(m_impl->pending, 8192U), '\n',
		[&](const error_code& ec, std::size_t size) {
			result = CImpl::readResult(ec, size);
		});
	m_impl->wait(std::chrono::seconds(secs));
	if (result > 0) {
		line.assign(m_impl->pending, 0, result);
		m_impl->pending.erase(0, result);
	}
	return result;
}

bool CTCPReaderWriterClient::write(const unsigned char* buffer, unsigned int length)
{
	std::lock_guard<std::mutex> lock(m_impl->ioMutex);
	if (!m_impl->socket.is_open() || !buffer || !length)
		return false;
	bool sent = false;
	asio::async_write(m_impl->socket, asio::buffer(buffer, length), [&](const error_code& ec, std::size_t size) {
		sent = !ec && size == length;
	});
	m_impl->wait(10s);
	return sent;
}

bool CTCPReaderWriterClient::writeLine(const std::string& line)
{
	if (line.empty())
		return true;
	const std::string data = line.back() == '\n' ? line : line + "\n";
	return write(reinterpret_cast<const unsigned char*>(data.data()), data.size());
}

void CTCPReaderWriterClient::close()
{
	std::lock_guard<std::mutex> lock(m_impl->ioMutex);
	error_code ignored;
	m_impl->socket.close(ignored);
	m_impl->pending.clear();
}
