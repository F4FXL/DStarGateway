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

#pragma once

#include "Thread.h"
#include <memory>
#include <string>

class CTCPReaderWriterServer : public CThread {
public:
	CTCPReaderWriterServer(const std::string& address, unsigned int port);
	CTCPReaderWriterServer(const std::string& address4, const std::string& address6, unsigned int port);
	~CTCPReaderWriterServer() override;

	unsigned int getPort() const;

	virtual bool start();

	virtual bool write(const unsigned char* buffer, unsigned int length);
	// Return -1 once at a session boundary so partial blocks can be discarded.
	virtual int  read(unsigned char* buffer, unsigned int length, unsigned int secs);

	virtual void stop();

	virtual void* Entry();

private:
	class CImpl;
	std::unique_ptr<CImpl> m_impl;
};
