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

#include "DTGHandler.h"
#include "AMBEData.h"
#include "DStarDefines.h"
#include "Log.h"
#include "SHA256.h"

#include <algorithm>
#include <array>
#include <chrono>
#include <cstdint>
#include <exception>

namespace {
using Digest = std::array<unsigned char, SHA256_DIGEST_SIZE>;

// DTG v1, section 5. HMAC-SHA256(password, nonce || module || "DTG1").
Digest authenticate(const std::string& password, const std::array<unsigned char, 16U>& nonce,
                    const std::string& module)
{
	alignas(uint32_t) std::array<unsigned char, 64U> key{};
	if (password.size() > key.size()) {
		CSHA256 hash;
		hash.buffer(reinterpret_cast<const unsigned char*>(password.data()), password.size(), key.data());
	} else {
		std::copy(password.begin(), password.end(), key.begin());
	}

	for (auto& byte : key)
		byte ^= 0x36U;

	CSHA256 inner;
	inner.processBlock(key.data(), key.size());
	inner.processBytes(nonce.data(), nonce.size());
	inner.processBytes(reinterpret_cast<const unsigned char*>(module.data()), module.size());
	inner.processBytes(reinterpret_cast<const unsigned char*>("DTG1"), 4U);
	alignas(uint32_t) Digest digest{};
	inner.finish(digest.data());

	for (auto& byte : key)
		byte ^= 0x36U ^ 0x5CU;

	CSHA256 outer;
	outer.processBlock(key.data(), key.size());
	outer.processBytes(digest.data(), digest.size());
	outer.finish(digest.data());
	return digest;
}
}

const CCallsignList* CDTGHandler::m_whiteList = nullptr;
const CCallsignList* CDTGHandler::m_blackList = nullptr;

CDTGHandler::CDTGHandler(const std::string& module, const TDTG& network, const TDTGInfo& info,
                         const std::string& address4, const std::string& address6, IP_SELECTION selection) :
m_module(module),
m_network(network),
m_info(info),
m_socket(address4, address6, 0U, 0U),
m_selection(selection)
{
}

void CDTGHandler::setWhiteList(const CCallsignList* list)
{
	m_whiteList = list;
}

void CDTGHandler::setBlackList(const CCallsignList* list)
{
	m_blackList = list;
}

bool CDTGHandler::isGroupCall(const std::string& yourCall)
{
	// Accept either alignment in the eight-byte URCALL field, never embedded spaces.
	const auto first = yourCall.find_first_not_of(' ');
	if (first == std::string::npos || yourCall.size() > LONG_CALLSIGN_LENGTH)
		return false;

	const auto last = yourCall.find_last_not_of(' ');
	return yourCall.find_first_not_of("0123456789", first) > last;
}

void CDTGHandler::resetStream()
{
	m_txHeader.setId(0U);
}

bool CDTGHandler::writeHeader(const CHeaderData& header)
{
	if (!isLinked() || header.getId() == 0U || (header.getFlag1() & REPEATER_CONTROL_MASK) != 0U) {
		resetStream();
		return false;
	}

	// DTG repeats the original radio header in every VOICE packet.
	m_txHeader = header;
	return true;
}

bool CDTGHandler::writeAMBE(const CAMBEData& frame)
{
	if (!isLinked() || m_txHeader.getId() == 0U || m_txHeader.getId() != frame.getId())
		return false;

	CDTGPacket packet;
	const bool sent = packet.setVoice(m_module, m_txHeader, frame) &&
	                  m_socket.write(packet.getData(), packet.getLength(), m_server);
	if (frame.isEnd())
		resetStream();

	return sent;
}

void CDTGHandler::start()
{
	if (m_state != STOPPED)
		return;

	m_delay = 1U;
	resolve();
}

void CDTGHandler::resolve()
{
	// Never wait for DNS in the loop that also handles radio frames.
	const CIPAddress literal(m_network.address);
	if (literal.isValid()) {
		connect({literal});
		return;
	}

	try {
		if (!m_lookup.valid())
			m_lookup = std::async(std::launch::async, [host = m_network.address]() { return CIPAddress::resolve(host); });
		m_state = RESOLVING;
	} catch (const std::exception& e) {
		CLog::logWarning("DTG %s: DNS lookup failed: %s", m_module.c_str(), e.what());
		retry();
	}
}

void CDTGHandler::connect(const std::vector<CIPAddress>& addresses)
{
	if (!m_socket.openWithIPv4Fallback(IPV6_SOURCE_PREFER_PUBLIC)) {
		retry();
		return;
	}

	const auto address = m_socket.selectAddress(addresses, m_selection);
	if (!address.isValid()) {
		CLog::logWarning("DTG %s: no usable address for %s", m_module.c_str(), m_network.address.c_str());
		retry();
		return;
	}

	m_server = CIPEndpoint(address, m_network.port);
	CDTGPacket packet;
	if (!packet.setConnect(m_module, "DStarGateway")) {
		CLog::logError("DTG: invalid module callsign '%s'", m_module.c_str());
		stop();
		return;
	}

	CLog::logInfo("DTG %s: connecting to %s at %s", m_module.c_str(), m_network.name.c_str(), m_server.toString().c_str());
	if (!m_socket.write(packet.getData(), packet.getLength(), m_server)) {
		retry();
		return;
	}

	m_state = CONNECTING;
	m_timer.start(m_delay);
}

void CDTGHandler::retry()
{
	stop();
	m_state = RETRY;
	m_timer.start(m_delay);
	m_delay = std::min(60U, m_delay * 2U);
}

void CDTGHandler::stop()
{
	endVoice();
	resetStream();
	m_timer.stop();
	m_poll.stop();
	m_socket.close();
	m_state = STOPPED;
}

void CDTGHandler::sendControl(DTG_PACKET_TYPE type)
{
	CDTGPacket packet;
	if (packet.setControl(m_module, type))
		m_socket.write(packet.getData(), packet.getLength(), m_server);
}

void CDTGHandler::sendInfo()
{
	CDTGPacket packet;
	if (packet.setInfo(m_module, m_info))
		m_socket.write(packet.getData(), packet.getLength(), m_server);
}

void CDTGHandler::setWatchdog(const std::string& text)
{
	if (m_info.watchdog == text)
		return;

	m_info.watchdog = text;
	if (isLinked())
		sendInfo();
}

void CDTGHandler::process(const CDTGPacket& packet)
{
	const auto type = packet.getType();
	if (type == DTG_DISCONNECT) {
		sendControl(DTG_DISC_ACK);
		CLog::logInfo("DTG %s: disconnected by %s", m_module.c_str(), m_network.name.c_str());
		stop();
		return;
	}
	if (isDisconnecting()) {
		if (type == DTG_DISC_ACK)
			stop();
		return;
	}

	if (type == DTG_NAK) {
		const auto reason = packet.getReason();
		const char* message;
		switch (reason) {
		case 1U: message = "module not registered"; break;
		case 2U: message = "wrong password"; break;
		case 3U: message = "session expired"; break;
		case 4U: message = "unsupported protocol version"; break;
		case 5U: message = "server busy"; break;
		default: message = "login refused"; break;
		}
		CLog::logWarning("DTG %s: %s sent NAK %u (%s)", m_module.c_str(), m_network.name.c_str(),
			static_cast<unsigned int>(reason), message);
		if (reason == 3U) {
			stop();
			start();
		} else if (reason == 5U) {
			retry();
		} else {
			stop();
		}
		return;
	}

	if (m_state == CONNECTING && type == DTG_CHALLENGE) {
		std::array<unsigned char, 16U> nonce{};
		CDTGPacket auth;
		packet.getChallenge(nonce);
		const auto mac = authenticate(m_network.password, nonce, m_module);
		if (!auth.setAuth(m_module, mac) || !m_socket.write(auth.getData(), auth.getLength(), m_server)) {
			retry();
			return;
		}

		m_state = AUTHENTICATING;
		m_timer.start(m_delay);
		return;
	}

	if (m_state == AUTHENTICATING && type == DTG_ACK) {
		m_state = LINKED;
		m_delay = 1U;
		m_timer.start(30U);
		m_poll.start();
		CLog::logInfo("DTG %s: connected to %s", m_module.c_str(), m_network.name.c_str());
		sendInfo();
		return;
	}

	if (isLinked() && (type == DTG_POLL || type == DTG_VOICE || type == DTG_TEXT)) {
		m_timer.start();
		if (type == DTG_VOICE && m_destination != nullptr)
			processVoice(packet);
		else if (type == DTG_TEXT)
			CLog::logInfo("DTG %s: %s", m_module.c_str(), packet.getText().c_str());
	}
}

void CDTGHandler::processVoice(const CDTGPacket& packet)
{
	CHeaderData header;
	CAMBEData frame;
	if (!packet.getVoice(header, frame))
		return;

	// Each VOICE packet carries MY, including late entry and sync frames.
	const auto my = header.getMyCall1();
	if ((m_whiteList != nullptr && !m_whiteList->isInList(my)) ||
	    (m_blackList != nullptr && m_blackList->isInList(my))) {
			CLog::logWarning("DTG %s: ignoring VOICE from %s (access denied)", m_module.c_str(), my.c_str());
			return;
		}

	const unsigned int stream = frame.getId();
	if (m_rxStream == 0U) {
		// Every packet carries a full header, even when joining mid-stream.
		if (frame.isEnd())
			return;

		// Keep the original header for sync repeats. The controller rewrites its copy.
		header.setId(CHeaderData::createId());
		m_rxHeader = header;
		if (!m_destination->process(header, DIR_OUTGOING, AS_DTG))
			return;

		m_rxStream = stream;
		CLog::logInfo("DTG %s: %s to %s", m_module.c_str(), my.c_str(), m_rxHeader.getYourCall().c_str());
	} else if (stream != m_rxStream) {
		return;
	} else if (frame.getSeq() == 0U && !frame.isEnd()) {
		// Homebrew controllers expect a duplicate header at each sync.
		header = m_rxHeader;
		m_destination->process(header, DIR_OUTGOING, AS_DUP);
	}

	m_rxSeq = frame.getSeq();
	m_rxTimer.start();
	frame.setId(m_rxHeader.getId());
	m_destination->process(frame, DIR_OUTGOING, AS_DTG);
	if (frame.isEnd()) {
		m_rxTimer.stop();
		m_rxStream = 0U;
	}
}

void CDTGHandler::endVoice()
{
	if (m_rxStream == 0U)
		return;

	// Close the RF stream on timeout, session loss or local RF takeover.
	CAMBEData end;
	end.setId(m_rxHeader.getId());
	end.setSeq((m_rxSeq + 1U) % 21U);
	end.setData(END_PATTERN_BYTES, DV_FRAME_LENGTH_BYTES);
	end.setEnd(true);
	m_destination->process(end, DIR_OUTGOING, AS_DTG);
	m_rxTimer.stop();
	m_rxStream = 0U;
}

void CDTGHandler::clock(unsigned int ms)
{
	if (m_state == STOPPED)
		return;

	if (m_state == RESOLVING) {
		if (m_lookup.wait_for(std::chrono::milliseconds(0)) == std::future_status::ready) {
			try {
				connect(m_lookup.get());
			} catch (const std::exception& e) {
				CLog::logWarning("DTG %s: lookup failed: %s", m_module.c_str(), e.what());
				retry();
			}
		}
		return;
	}

	m_rxTimer.clock(ms);
	if (m_rxTimer.hasExpired())
		endVoice();

	m_timer.clock(ms);
	m_poll.clock(ms);
	if (m_state == RETRY) {
		if (m_timer.hasExpired())
			resolve();
		return;
	}

	// Bound work per tick and ignore datagrams from other endpoints or modules.
	for (unsigned int i = 0U; i < 16U; ++i) {
		unsigned char buffer[256U];
		CIPEndpoint sender;
		const int length = m_socket.read(buffer, sizeof(buffer), sender);
		if (length <= 0)
			break;

		CDTGPacket packet;
		if (sender == m_server && packet.setData(buffer, length, m_module)) {
			const auto previous = m_state;
			process(packet);
			if (previous != m_state)
				return;
		}
	}

	if (m_timer.hasExpired()) {
		if (isDisconnecting()) {
			if (m_disconnects < 3U) {
				sendControl(DTG_DISCONNECT);
				++m_disconnects;
				m_timer.start();
			} else {
				stop();
			}
			return;
		}
		if (isLinked())
			CLog::logWarning("DTG %s: %s timed out", m_module.c_str(), m_network.name.c_str());
		else
			m_delay = std::min(60U, m_delay * 2U);
		stop();
		resolve();
	} else if (isLinked() && m_poll.hasExpired()) {
		sendControl(DTG_POLL);
		m_poll.start();
	}
}

void CDTGHandler::disconnect()
{
	if (isDisconnecting())
		return;
	if (!isLinked()) {
		stop();
		return;
	}

	endVoice();
	resetStream();
	m_poll.stop();
	m_state = DISCONNECTING;
	m_disconnects = 0U;
	sendControl(DTG_DISCONNECT);
	m_timer.start(1U);
}
