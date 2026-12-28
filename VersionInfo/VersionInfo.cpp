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

 #include "GitVersion.h"
 #include "VersionInfo.h"

const std::string CVersionInfo::PRODUCT_NAME = "DStarGateway";
const std::string CVersionInfo::VENDOR_NAME = "Geoffrey Merck F4FXL / KC3FRA and Contributors";
const std::string CVersionInfo::VERSION = "1.1";
const std::string CVersionInfo::LONG_VERSION = CVersionInfo::VERSION + "-" + gitversion;
const std::string CVersionInfo::FULL_PRODUCT_NAME = CVersionInfo::PRODUCT_NAME + " v" + CVersionInfo::VERSION + "-" + gitversion + "-" + gitBranch;
const std::string CVersionInfo::SHORT_PRODUCT_NAME = "DStarGW v" + CVersionInfo::VERSION + "-" + ::gitversion;