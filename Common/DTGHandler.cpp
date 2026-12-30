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
#include <thread>
#include <utility>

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

std::vector<std::unique_ptr<CDTGHandler>> CDTGHandler::m_sessions;
IDTGEvents* CDTGHandler::m_events = nullptr;
CDTGProtocolHandlerPool* CDTGHandler::m_pool = nullptr;
const CCallsignList* CDTGHandler::m_whiteList = nullptr;
const CCallsignList* CDTGHandler::m_blackList = nullptr;

CDTGHandler::CDTGHandler(const std::string& module, const TDTG& network, const TDTGInfo& info, IRepeaterCallback* destination) :
m_module(module),
m_network(network),
m_logPrefix("[" + network.name + "] DTG " + module),
m_info(info),
m_destination(destination),
m_protocol(nullptr),
m_relinking(false)
{
}

CDTGHandler::~CDTGHandler()
{
	releaseProtocol();
}

CDTGHandler* CDTGHandler::add(const std::string& module, const TDTG& network, const TDTGInfo& info, IRepeaterCallback* destination)
{
	// Modules are configured before the gateway thread installs the UDP pool.
	std::unique_ptr<CDTGHandler> session(new CDTGHandler(module, network, info, destination));
	m_sessions.push_back(std::move(session));
	return m_sessions.back().get();
}

void CDTGHandler::startup()
{
	for (const auto& session : m_sessions)
		session->start(DTGEvent::Startup);
}

void CDTGHandler::clock(unsigned int ms)
{
	for (const auto& session : m_sessions)
		session->clockInt(ms);
}

void CDTGHandler::unlink()
{
	// Send all disconnects before waiting for any reply. The main loop has stopped.
	for (const auto& session : m_sessions)
		session->disconnect();

	auto last = std::chrono::steady_clock::now();
	while (std::any_of(m_sessions.begin(), m_sessions.end(),
	                   [](const auto& session) { return session->isDisconnecting(); })) {
		std::this_thread::sleep_for(std::chrono::milliseconds(10));
		const auto now = std::chrono::steady_clock::now();
		clock(std::chrono::duration_cast<std::chrono::milliseconds>(now - last).count());
		last = now;
	}
}

void CDTGHandler::finalise()
{
	// Session destructors return their transports to the pool.
	m_sessions.clear();
	m_events = nullptr;
	m_pool = nullptr;
}

void CDTGHandler::setDTGProtocolHandlerPool(CDTGProtocolHandlerPool* pool)
{
	m_pool = pool;
}

void CDTGHandler::releaseProtocol()
{
	if (m_protocol != nullptr) {
		m_pool->release(m_protocol);
		m_protocol = nullptr;
	}
}

void CDTGHandler::setEvents(IDTGEvents* events)
{
	m_events = events;
}

void CDTGHandler::report(DTGEvent event)
{
	// A backoff sequence is a single transition, even if several attempts fail.
	if (event == DTGEvent::Relinking && m_relinking)
		return;

	m_relinking = event == DTGEvent::Relinking;
	if (m_events != nullptr)
		m_events->onDTGEvent(m_module, event, m_network.name);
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
		CLog::logWarning("%s: cannot route %s to %s", m_logPrefix.c_str(), header.getMyCall1().c_str(), header.getYourCall().c_str());
		return false;
	}

	// DTG repeats the original radio header in every VOICE packet.
	m_txHeader = header;
	CLog::logInfo("%s: %s to %s", m_logPrefix.c_str(), header.getMyCall1().c_str(), header.getYourCall().c_str());
	return true;
}

bool CDTGHandler::writeAMBE(const CAMBEData& frame)
{
	if (!isLinked() || m_txHeader.getId() == 0U || m_txHeader.getId() != frame.getId())
		return false;

	CDTGPacket packet;
	const bool sent = packet.setVoice(m_module, m_txHeader, frame) && m_protocol->write(packet);
	if (frame.isEnd())
		resetStream();

	return sent;
}

void CDTGHandler::start(DTGEvent event)
{
	if (m_state != STOPPED)
		return;

	report(event);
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
		CLog::logWarning("%s: DNS lookup failed: %s", m_logPrefix.c_str(), e.what());
		retry();
	}
}

void CDTGHandler::connect(const std::vector<CIPAddress>& addresses)
{
	if (m_pool == nullptr) {
		CLog::logError("%s: protocol handler pool not configured", m_logPrefix.c_str());
		stop();
		return;
	}

	m_protocol = m_pool->getHandler(m_module, addresses, m_network.port);
	if (m_protocol == nullptr) {
		CLog::logWarning("%s: no usable address for %s", m_logPrefix.c_str(), m_network.address.c_str());
		retry();
		return;
	}

	CDTGPacket packet;
	if (!packet.setConnect(m_module, "DStarGateway")) {
		CLog::logError("%s: invalid module callsign", m_logPrefix.c_str());
		stop();
		return;
	}

	CLog::logInfo("%s: connecting to %s", m_logPrefix.c_str(), m_protocol->getServer().toString().c_str());
	if (!m_protocol->write(packet)) {
		retry();
		return;
	}

	m_state = CONNECTING;
	m_timer.start(m_delay);
}

void CDTGHandler::retry()
{
	report(DTGEvent::Relinking);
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
	releaseProtocol();
	m_state = STOPPED;
}

void CDTGHandler::sendControl(DTG_PACKET_TYPE type)
{
	CDTGPacket packet;
	if (packet.setControl(m_module, type))
		m_protocol->write(packet);
}

void CDTGHandler::sendInfo()
{
	CDTGPacket packet;
	if (packet.setInfo(m_module, m_info))
		m_protocol->write(packet);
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
		if (!isDisconnecting())
			report(DTGEvent::Closed);
		CLog::logInfo("%s: disconnected by server", m_logPrefix.c_str());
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
		CLog::logWarning("%s: server sent NAK %u (%s)", m_logPrefix.c_str(),
			static_cast<unsigned int>(reason), message);
		if (reason == 3U) {
			stop();
			start(DTGEvent::Relinking);
		} else if (reason == 5U) {
			retry();
		} else {
			report(DTGEvent::Refused);
			stop();
		}
		return;
	}

	if (m_state == CONNECTING && type == DTG_CHALLENGE) {
		std::array<unsigned char, 16U> nonce{};
		CDTGPacket auth;
		packet.getChallenge(nonce);
		const auto mac = authenticate(m_network.password, nonce, m_module);
		if (!auth.setAuth(m_module, mac) || !m_protocol->write(auth)) {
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
		CLog::logInfo("%s: connected to %s", m_logPrefix.c_str(), m_protocol->getServer().toString().c_str());
		sendInfo();
		report(DTGEvent::Established);
		return;
	}

	if (isLinked() && (type == DTG_POLL || type == DTG_VOICE || type == DTG_TEXT)) {
		m_timer.start();
		if (type == DTG_VOICE && m_destination != nullptr)
			processVoice(packet);
		else if (type == DTG_TEXT)
			CLog::logInfo("%s: %s", m_logPrefix.c_str(), packet.getText().c_str());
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
			CLog::logWarning("%s: ignoring VOICE from %s (access denied)", m_logPrefix.c_str(), my.c_str());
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
		CLog::logInfo("%s: %s to %s", m_logPrefix.c_str(), my.c_str(), m_rxHeader.getYourCall().c_str());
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

void CDTGHandler::clockInt(unsigned int ms)
{
	if (m_state == STOPPED)
		return;

	if (m_state == RESOLVING) {
		if (m_lookup.wait_for(std::chrono::milliseconds(0)) == std::future_status::ready) {
			try {
				connect(m_lookup.get());
			} catch (const std::exception& e) {
				CLog::logWarning("%s: lookup failed: %s", m_logPrefix.c_str(), e.what());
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
		CDTGPacket packet;
		const auto result = m_protocol->read(packet);
		if (result == CDTGProtocolHandler::ReadResult::Idle)
			break;
		if (result == CDTGProtocolHandler::ReadResult::Ignored)
			continue;

		const auto previous = m_state;
		process(packet);
		if (previous != m_state)
			return;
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
			CLog::logWarning("%s: server timed out", m_logPrefix.c_str());
		else
			m_delay = std::min(60U, m_delay * 2U);
		report(DTGEvent::Relinking);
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
