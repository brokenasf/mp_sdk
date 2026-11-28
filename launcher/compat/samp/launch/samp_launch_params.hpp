#pragma once

#include <launch/launch_params.hpp>
#include <type_traits>
#include <utility>

namespace samp_launch {
	inline constexpr uint32_t magic = 0x31534c4f; // OLS1
	inline constexpr uint32_t version = 1;
	// ABI capacity matches MAX_PLAYER_NAME; stock browser admission can be stricter (3..20).
	inline constexpr size_t max_nickname_bytes = 24;
	// RakPeer::SetIncomingPassword stores its length in an unsigned byte.
	inline constexpr size_t max_password_bytes = 255;
	inline constexpr char nickname_characters[] =
		"abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_[]()$@.=";
	enum class e_profile : uint16_t { r4 = 4, r5 = 5 };

	struct params_t {
		uint32_t m_magic;
		uint32_t m_size;
		uint32_t m_version;
		uint16_t m_port;
		e_profile m_profile;
		char m_host[::launch::k_max_host_bytes + 1];
		char m_nickname[max_nickname_bytes + 1];
		char m_password[max_password_bytes + 1];
	};
	static_assert(std::is_standard_layout_v<params_t> && std::is_trivially_copyable_v<params_t>);
	static_assert(offsetof(params_t, m_magic) == 0 && offsetof(params_t, m_size) == 4);
	static_assert(offsetof(params_t, m_version) == 8 && offsetof(params_t, m_port) == 12);
	static_assert(offsetof(params_t, m_profile) == 14 && offsetof(params_t, m_host) == 16);
	static_assert(offsetof(params_t, m_nickname) == 270 && offsetof(params_t, m_password) == 295);
	static_assert(sizeof(params_t) == 552);

	struct values_t {
		std::string m_host;
		uint16_t m_port = 0;
		e_profile m_profile = e_profile::r5;
		std::string m_nickname;
		std::string m_password;
	};

	inline bool is_valid(const values_t& values)
	{
		return parsing::is_text_of(values.m_host, ::launch::k_max_host_bytes, parsing::host_name_characters)
			&& values.m_port != 0 && (values.m_profile == e_profile::r4 || values.m_profile == e_profile::r5)
			&& values.m_nickname.size() >= 3
			&& parsing::is_text_of(values.m_nickname, max_nickname_bytes, nickname_characters)
			&& values.m_password.size() <= max_password_bytes && values.m_password.find('\0') == std::string::npos;
	}

	inline bool write(const values_t& values, params_t& params)
	{
		if (!is_valid(values)) return false;
		params_t parsed{};
		parsed.m_magic = magic;
		parsed.m_size = sizeof(params_t);
		parsed.m_version = version;
		parsed.m_port = values.m_port;
		parsed.m_profile = values.m_profile;
		std::memcpy(parsed.m_host, values.m_host.data(), values.m_host.size());
		std::memcpy(parsed.m_nickname, values.m_nickname.data(), values.m_nickname.size());
		std::memcpy(parsed.m_password, values.m_password.data(), values.m_password.size());
		params = parsed;
		return true;
	}

	inline bool read(const params_t& params, values_t& values)
	{
		if (params.m_magic != magic || params.m_size != sizeof(params_t) || params.m_version != version) return false;
		const auto bounded = [](const char* field, size_t size, std::string& target) {
			const void* end = std::memchr(field, 0, size);
			if (!end) return false;
			target.assign(field, static_cast<const char*>(end) - field);
			return true;
		};
		values_t parsed;
		parsed.m_port = params.m_port;
		parsed.m_profile = params.m_profile;
		if (!bounded(params.m_host, sizeof(params.m_host), parsed.m_host)
			|| !bounded(params.m_nickname, sizeof(params.m_nickname), parsed.m_nickname)
			|| !bounded(params.m_password, sizeof(params.m_password), parsed.m_password) || !is_valid(parsed)) return false;
		values = std::move(parsed);
		return true;
	}
}


