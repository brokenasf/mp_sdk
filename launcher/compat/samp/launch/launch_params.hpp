#pragma once

#ifndef ORVEX_SHARED_LAUNCH_PARAMS_H
#define ORVEX_SHARED_LAUNCH_PARAMS_H

#include <cstddef>
#include <cstdint>
#include <cstring>
#include <string>

#include <utilities/text_parse.hpp>

/**
 * Launch parameters of one game run: the game server (host, port) and its login ticket (contracts/ticket.md, sections 1
 * and 4). The launcher writes one params_t into the game process (VirtualAllocEx) and passes its address to the client's
 * OrvexInitialize. Version 2 ("TLP2"); version 1 ("TLP1", nickname) is refused. Plain fixed layout, no pointers.
 */
namespace launch {
	constexpr uint32_t k_magic = 0x32504C54;		// "TLP2" in memory
	constexpr uint32_t k_version = 2;
	constexpr size_t k_max_host_bytes = 253;		// a DNS name
	constexpr size_t k_max_ticket_bytes = 1023;		// contracts/ticket.md: the ticket string, without the terminating NUL
	constexpr size_t k_max_server_id_bytes = 32;	// id of a server in the registry, e.g. los-santos
	constexpr const char k_ticket_prefix[] = "ORT1.";
	constexpr const char k_server_id_characters[] = "abcdefghijklmnopqrstuvwxyz0123456789-";
	constexpr const char k_ticket_characters[] =
		"abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789-_.";

	struct params_t {
		uint32_t m_magic;
		uint32_t m_size;							// sizeof(params_t)
		uint32_t m_version;
		uint16_t m_port;							// 1..65535
		char m_host[k_max_host_bytes + 1];			// zero-terminated, parsing::host_name_characters
		char m_ticket[k_max_ticket_bytes + 1];		// zero-terminated, ORT1.<payload>.<signature>
	};
	static_assert(offsetof(params_t, m_magic) == 0);
	static_assert(offsetof(params_t, m_size) == 4);
	static_assert(offsetof(params_t, m_version) == 8);
	static_assert(offsetof(params_t, m_port) == 12);
	static_assert(offsetof(params_t, m_host) == 14);
	static_assert(offsetof(params_t, m_ticket) == 268);
	static_assert(sizeof(params_t) == 1292);

	struct values_t {
		std::string m_host;
		uint16_t m_port = 0;
		std::string m_ticket;
	};

	// A server id from the registry: 1..32 bytes of [a-z0-9-]. Used for orvex:// links and launcher requests.
	inline bool is_valid_server_id(const std::string& server_id)
	{
		return parsing::is_text_of(server_id, k_max_server_id_bytes, k_server_id_characters);
	}

	inline bool is_valid_ticket(const std::string& ticket)
	{
		return ticket.size() > sizeof(k_ticket_prefix) - 1 && ticket.compare(0, sizeof(k_ticket_prefix) - 1, k_ticket_prefix) == 0
			&& parsing::is_text_of(ticket, k_max_ticket_bytes, k_ticket_characters);
	}

	inline bool is_valid(const values_t& values)
	{
		return parsing::is_text_of(values.m_host, k_max_host_bytes, parsing::host_name_characters)
			&& values.m_port != 0 && is_valid_ticket(values.m_ticket);
	}

	// Launcher side. False when a value breaks its rule; params is then left untouched.
	inline bool write(const values_t& values, params_t& params)
	{
		if (!is_valid(values))
			return false;
		params = {};
		params.m_magic = k_magic;
		params.m_size = sizeof(params_t);
		params.m_version = k_version;
		params.m_port = values.m_port;
		std::memcpy(params.m_host, values.m_host.data(), values.m_host.size());
		std::memcpy(params.m_ticket, values.m_ticket.data(), values.m_ticket.size());
		return true;
	}

	// Client side, on a copy of the launcher's block. False for another layout version or a value breaking its rule.
	inline bool read(const params_t& params, values_t& values)
	{
		if (params.m_magic != k_magic || params.m_size != sizeof(params_t) || params.m_version != k_version)
			return false;
		const auto text = [](const char* field, size_t capacity) {
			return std::string(field, strnlen(field, capacity));
		};
		values.m_host = text(params.m_host, sizeof(params.m_host));
		values.m_port = params.m_port;
		values.m_ticket = text(params.m_ticket, sizeof(params.m_ticket));
		return is_valid(values);
	}
}

#endif
