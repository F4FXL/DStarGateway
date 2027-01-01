/*
CIRCDDB - ircDDB client library in C++

Copyright (C) 2010   Michael Dirska, DL1BFF (dl1bff@mdx.de)
Copyright (c) 2017 by Thomas A. Early N7TAE
Copyright (c) 2021-2026 by Geoffrey Merck F4FXL / KC3FRA

This program is free software: you can redistribute it and/or modify
it under the terms of the GNU General Public License as published by
the Free Software Foundation, either version 2 of the License, or
(at your option) any later version.

This program is distributed in the hope that it will be useful,
but WITHOUT ANY WARRANTY; without even the implied warranty of
MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
GNU General Public License for more details.

You should have received a copy of the GNU General Public License
along with this program.  If not, see <http://www.gnu.org/licenses/>.
*/

#include "IRCReceiver.h"
#include "TCPReaderWriterClient.h"

#include <chrono>
#include <thread>

IRCReceiver::IRCReceiver(CTCPReaderWriterClient& socket, IRCMessageQueue *q) :
m_socket(socket),
m_recvQ(q)
{
}

IRCReceiver::~IRCReceiver()
{
}

void IRCReceiver::startWork()
{
	m_terminateThread = false;
	m_future = std::async(std::launch::async, &IRCReceiver::Entry, this);
}

void IRCReceiver::stopWork()
{
	m_terminateThread = true;
	m_future.get();
}

void IRCReceiver::Entry()
{
	IRCMessage *m = new IRCMessage();
	int state = 0;

	while (! m_terminateThread) {
		unsigned char buf[200];
		// The shared TCP client serializes reads and writes. Give the
		// protocol thread a chance to write between bounded reads.
		int r = m_socket.read(buf, sizeof buf, 0U, 50U);
		std::this_thread::sleep_for(std::chrono::milliseconds(1));

		if (r < 0) {
			m_recvQ->signalEOF();
			break;
		}

		for (int i=0; i < r; i++) {
			char b = buf[i];
			if (b > 0) {
				if (b == '\n') {
					m_recvQ->putMessage(m);
					m = new IRCMessage();
					state = 0;
				}
				else if (b != '\r') {
					switch (state) {
						case 0:	// command
							if (b == ':')
								state = 1; // m_prefix
							else if (b != ' ') {
								m->m_command.push_back(b);
								state = 2; // command
							}
							break;

						case 1:	// m_prefix
							if (b == ' ')
								state = 2; // command is next
							else
								m->m_prefix.push_back(b);
							break;

						case 2:
							if (b == ' ') {
								state = 3; // params are next
								m->m_numParams = 1;
								m->m_params.push_back(std::string(""));
							} else
								m->m_command.push_back(b);
							break;

						case 3:
							if (b == ' ') {
								m->m_numParams++;
								if (m->m_numParams >= 15)
									state = 5; // ignore the rest
								m->m_params.push_back(std::string(""));
							} else if (b==':' && m->m_params[m->m_numParams-1].size()==0)
								state = 4; // rest of line is this param
							else
								m->m_params[m->m_numParams-1].push_back(b);
							break;

						case 4:
							m->m_params[m->m_numParams-1].push_back(b);
							break;
					} // switch
				}
			} // if
		} // for
	} // while
	delete m;
}
