/*
 *   Copyright (C) 2011 by Jonathan Naylor G4KLX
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

#include "TCPReaderWriterServer.h"
#include "Log.h"
#include "AsioAddress.h"
#include "TCPReaderWriterClient.h"
#include <boost/asio/io_context.hpp>
#include <boost/asio/ip/tcp.hpp>
#include <boost/asio/ip/v6_only.hpp>
#include <atomic>
#include <mutex>

namespace asio = boost::asio;
using asio::ip::tcp;
using boost::system::error_code;

namespace {
std::string legacyAddress(const std::string& host)
{
	if (host.empty())
		return "0.0.0.0";
	for (const auto& address : CIPAddress::resolve(host)) {
		if (address.isIPv4())
			return address.toString();
	}
	return {};
}
}

class CTCPReaderWriterServer::CImpl {
public:
	CImpl(const std::string& address4, const std::string& address6, unsigned int requestedPort) :
		local4(address4), local6(address6), requested(requestedPort) {}

	const std::string local4, local6;
	const unsigned int requested;
	unsigned int port{0U};
	asio::io_context context;
	tcp::acceptor v4{context}, v6{context};
	std::atomic<bool> running{false};
	std::mutex mutex;
	std::unique_ptr<CTCPReaderWriterClient> client;
	bool disconnected{false};

	error_code listen(tcp::acceptor& listener, const CIPAddress& address)
	{
		error_code ec;
		tcp::endpoint endpoint(CAsioAddress::toNative(address), static_cast<unsigned short>(port));
		listener.open(endpoint.protocol(), ec);
		if (!ec && address.isIPv6())
			listener.set_option(asio::ip::v6_only(true), ec);
		if (!ec)
			listener.set_option(tcp::acceptor::reuse_address(true), ec);
		if (!ec)
			listener.bind(endpoint, ec);
		if (!ec)
			listener.listen(5, ec);
		if (!ec)
			listener.non_blocking(true, ec);
		if (!ec)
			port = listener.local_endpoint(ec).port();
		if (ec) {
			error_code ignored;
			listener.close(ignored);
		}
		return ec;
	}

	void close()
	{
		error_code ignored;
		v4.close(ignored);
		v6.close(ignored);
		std::lock_guard<std::mutex> lock(mutex);
		client.reset();
		disconnected = false;
		port = 0U;
	}

	void acceptOne(tcp::acceptor& listener)
	{
		if (!listener.is_open())
			return;
		tcp::socket peer(context);
		error_code ec;
		listener.accept(peer, ec);
		if (ec == asio::error::would_block || ec == asio::error::try_again)
			return;
		if (ec) {
			CLog::logError("TCP accept on port %u failed: %s", port, ec.message().c_str());
			return;
		}

		// D-RATS supports one active connection across both listeners.
		std::lock_guard<std::mutex> lock(mutex);
		if (client)
			return;
		auto connection = std::make_unique<CTCPReaderWriterClient>(peer.release(ec));
		if (!ec && connection->open()) {
			client = std::move(connection);
			CLog::logInfo("Incoming TCP connection on port %u", port);
		}
	}
};

CTCPReaderWriterServer::CTCPReaderWriterServer(const std::string& address, unsigned int port) :
	CTCPReaderWriterServer(legacyAddress(address), "", port) {}

CTCPReaderWriterServer::CTCPReaderWriterServer(const std::string& address4, const std::string& address6, unsigned int port) :
	CThread("TCP server"), m_impl(std::make_unique<CImpl>(address4, address6, port)) {}

CTCPReaderWriterServer::~CTCPReaderWriterServer()
{
	stop();
}

unsigned int CTCPReaderWriterServer::getPort() const
{
	return m_impl->port;
}

bool CTCPReaderWriterServer::start()
{
	auto& impl = *m_impl;
	if (impl.running)
		return true;
	const CIPAddress address4(impl.local4), address6(impl.local6);
	if (impl.requested > UINT16_MAX || (impl.local4.empty() && impl.local6.empty()) ||
	    (!impl.local4.empty() && !address4.isIPv4()) || (!impl.local6.empty() && !address6.isIPv6())) {
		CLog::logError("Invalid TCP listen address or port");
		return false;
	}

	impl.port = impl.requested;
	error_code ec;
	if (address4.isIPv4())
		ec = impl.listen(impl.v4, address4);
	if (!ec && address6.isIPv6()) {
		ec = impl.listen(impl.v6, address6);
		if (impl.v4.is_open() && (ec == boost::system::errc::address_family_not_supported ||
		    ec == boost::system::errc::protocol_not_supported || ec == boost::system::errc::address_not_available)) {
			CLog::logWarning("TCP IPv6 unavailable (%s), keeping IPv4 on port %u", ec.message().c_str(), impl.port);
			ec.clear();
		}
	}
	if (ec) {
		CLog::logError("TCP listen on port %u failed: %s", impl.port, ec.message().c_str());
		impl.close();
		return false;
	}

	impl.running = true;
	Create();
	Run();
	return true;
}

void* CTCPReaderWriterServer::Entry()
{
	while (m_impl->running) {
		m_impl->acceptOne(m_impl->v4);
		m_impl->acceptOne(m_impl->v6);
		Sleep(25UL);
	}
	return nullptr;
}

int CTCPReaderWriterServer::read(unsigned char* buffer, unsigned int length, unsigned int secs)
{
	std::lock_guard<std::mutex> lock(m_impl->mutex);
	if (m_impl->disconnected) {
		m_impl->disconnected = false;
		return -1;
	}
	if (!m_impl->client)
		return 0;
	const int count = m_impl->client->read(buffer, length, secs);
	if (count < 0) {
		m_impl->client.reset();
		return -1;
	}
	return count;
}

bool CTCPReaderWriterServer::write(const unsigned char* buffer, unsigned int length)
{
	std::lock_guard<std::mutex> lock(m_impl->mutex);
	if (!m_impl->client || m_impl->client->write(buffer, length))
		return true;
	m_impl->client.reset();
	m_impl->disconnected = true;
	return false;
}

void CTCPReaderWriterServer::stop()
{
	if (m_impl->running.exchange(false)) {
		Wait();
		m_impl->close();
	}
}
