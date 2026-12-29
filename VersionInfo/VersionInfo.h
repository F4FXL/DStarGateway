/*
 *   Copyright (C) 2010-2015 by Jonathan Naylor G4KLX
 *   Copyright (c) 2017 by Thomas A. Early N7TAE
 *   Copyright (c) 2021 by Geoffrey Merck F4FXL / KC3FRA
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

#include <string>

class CVersionInfo {
public:
    static const std::string& getProductName() { return PRODUCT_NAME; }
    static const std::string& getVendorName() { return VENDOR_NAME; }
    static const std::string& getVersion() { return VERSION; }
    static const std::string& getLongVersion() { return LONG_VERSION; }
    static const std::string& getFullProductName() { return FULL_PRODUCT_NAME; }
    static const std::string& getShortProductName() { return SHORT_PRODUCT_NAME; }
    static const std::string getOptionalFeatures() { 
        std::string optionalFeatures = "MQTT Support:";
#ifdef USE_MQTT
            optionalFeatures += " yes";
#else
            optionalFeatures += " no";
#endif
#ifdef USE_GPSD
            optionalFeatures += ", GPSD Support: yes";
#else
            optionalFeatures += ", GPSD Support: no";
#endif
        return optionalFeatures;
    }

private :
    static const std::string PRODUCT_NAME;
    static const std::string VENDOR_NAME;
    static const std::string VERSION;
    static const std::string LONG_VERSION;
    static const std::string FULL_PRODUCT_NAME;
    static const std::string SHORT_PRODUCT_NAME;
};