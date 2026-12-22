// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once

// Private bridge for BaseCommon implementation files only.
#include "IPAddress.h"
#include <boost/asio/ip/address.hpp>

class CAsioAddress {
public:
	static CIPAddress fromNative(const boost::asio::ip::address& address);
	static boost::asio::ip::address toNative(const CIPAddress& address);
};
