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

#include <cstdint>

// Source selection is independent of the destination family preference.
enum IPV6_SOURCE_PREFERENCE {
	IPV6_SOURCE_DEFAULT,
	IPV6_SOURCE_PREFER_PUBLIC
};

// Family flags enable candidates. A preference alone never enables a family.
enum IP_SELECTION : unsigned char {
	IPS_NONE             = 0,
	IPS_IPV4             = 1U << 0,
	IPS_IPV6             = 1U << 1,
	IPS_PREFER_IPV6      = 1U << 2,
	IPS_DUAL             = IPS_IPV4 | IPS_IPV6,
	IPS_DUAL_PREFER_IPV4 = IPS_DUAL,
	IPS_DUAL_PREFER_IPV6 = IPS_DUAL | IPS_PREFER_IPV6
};
