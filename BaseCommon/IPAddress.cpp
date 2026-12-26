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

#include "AsioAddress.h"
#include <boost/asio/ip/udp.hpp>
#include <algorithm>
#include <cassert>

namespace ip = boost::asio::ip;

CIPAddress CAsioAddress::fromNative(const ip::address& address)
{
	CIPAddress result;
	if (address.is_v4()) {
		result.m_family = CIPAddress::Family::IPv4;
		auto bytes = address.to_v4().to_bytes();
		std::copy(bytes.begin(), bytes.end(), result.m_bytes.begin());
	} else {
		result.m_family = CIPAddress::Family::IPv6;
		result.m_bytes = address.to_v6().to_bytes();
		result.m_scope = address.to_v6().scope_id();
	}
	return result;
}

ip::address CAsioAddress::toNative(const CIPAddress& address)
{
	assert(address.isValid());
	if (address.isIPv6())
		return ip::address_v6(address.m_bytes, address.m_scope);
	ip::address_v4::bytes_type bytes;
	std::copy_n(address.m_bytes.begin(), bytes.size(), bytes.begin());
	return ip::address_v4(bytes);
}

CIPAddress::CIPAddress(const std::string& literal)
{
	boost::system::error_code ec;
	auto addr = ip::make_address(literal, ec);
	if (!ec)
		*this = CAsioAddress::fromNative(addr);
}

bool CIPAddress::isLoopback() const
{
	return isValid() && CAsioAddress::toNative(*this).is_loopback();
}

std::string CIPAddress::toString() const
{
	return isValid() ? CAsioAddress::toNative(*this).to_string() : std::string();
}

std::vector<CIPAddress> CIPAddress::resolve(const std::string& host)
{
	return resolve(host, Family::Invalid);
}

std::vector<CIPAddress> CIPAddress::resolve(const std::string& host, Family family)
{
	if (host.empty())
		return {};
	CIPAddress literal(host);
	if (literal.isValid()) {
		if (family != Family::Invalid && literal.getFamily() != family)
			return {};
		return {literal};
	}

	boost::asio::io_context context;
	ip::udp::resolver resolver(context);
	boost::system::error_code ec;
	const auto flags = ip::resolver_base::numeric_service;
	ip::udp::resolver::results_type results;
	if (family == Family::IPv4)
		results = resolver.resolve(ip::udp::v4(), host, "0", flags, ec);
	else if (family == Family::IPv6)
		results = resolver.resolve(ip::udp::v6(), host, "0", flags, ec);
	else
		results = resolver.resolve(host, "0", flags, ec);
	std::vector<CIPAddress> addresses;
	if (!ec) {
		for (const auto& entry : results) {
			auto addr = CAsioAddress::fromNative(entry.endpoint().address());
			if (std::find(addresses.begin(), addresses.end(), addr) == addresses.end())
				addresses.push_back(addr);
		}
	}
	return addresses;
}
