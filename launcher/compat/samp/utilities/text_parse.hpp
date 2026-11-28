#pragma once

#ifndef ORVEX_SHARED_UTILITIES_TEXT_PARSE_H
#define ORVEX_SHARED_UTILITIES_TEXT_PARSE_H

#include <cerrno>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <istream>
#include <string>

/**
 * Numbers and names read from text: database values (item params, job settings), .cfg files of custom models and chat
 * arguments. The whole text must be the value; nothing is trimmed (trim() first where spaces are allowed).
 */
namespace parsing {
	// A-Z to a-z only: names and codes are ASCII, other bytes (UTF-8) stay as they are.
	inline std::string to_lower_ascii(std::string text)
	{
		for (auto& character : text) {
			if (character >= 'A' && character <= 'Z')
				character = (char)(character - 'A' + 'a');
		}
		return text;
	}

	/**
	 * Case folding of UTF-8 text: A-Z and the Russian alphabet (А-Я, Ё) to lower case, other bytes stay.
	 *   names   Ё -> ё: as lower() of a unique index in a UTF-8 database (mapping projects, GPS categories).
	 *   search  ё and Ё -> е: a query typed with е finds a name with ё (mapping editor lists, /gps search).
	 */
	enum class e_fold { names, search };
	inline std::string fold_case(const std::string& text, e_fold mode)
	{
		std::string out;
		out.reserve(text.size());
		for (size_t i = 0; i < text.size(); i++) {
			const unsigned char c = (unsigned char)text[i];
			const unsigned char next = i + 1 < text.size() ? (unsigned char)text[i + 1] : 0;
			if (c >= 'A' && c <= 'Z')
				out += (char)(c - 'A' + 'a');
			else if (c == 0xD0 && next >= 0x90 && next <= 0x9F) {		// А-П -> а-п
				out += (char)0xD0;
				out += (char)(next + 0x20);
				i++;
			}
			else if (c == 0xD0 && next >= 0xA0 && next <= 0xAF) {	// Р-Я -> р-я
				out += (char)0xD1;
				out += (char)(next - 0x20);
				i++;
			}
			else if ((c == 0xD0 && next == 0x81) || (mode == e_fold::search && c == 0xD1 && next == 0x91)) {
				if (mode == e_fold::search) {						// Ё, ё -> е
					out += (char)0xD0;
					out += (char)0xB5;
				}
				else {												// Ё -> ё
					out += (char)0xD1;
					out += (char)0x91;
				}
				i++;
			}
			else
				out += (char)c;
		}
		return out;
	}

	inline std::string trim(const std::string& text)
	{
		const size_t first = text.find_first_not_of(" \t\r\n");
		if (first == std::string::npos)
			return {};
		return text.substr(first, text.find_last_not_of(" \t\r\n") - first + 1);
	}

	// True when text is 1..max_size bytes long and every byte is one of allowed (a list of characters).
	inline bool is_text_of(const std::string& text, size_t max_size, const char* allowed)
	{
		return !text.empty() && text.size() <= max_size && text.find_first_not_of(allowed) == std::string::npos;
	}

	// Letters, digits, '.' and '-': an IPv4 address or host name in the server .cfg and the launcher's server list.
	inline constexpr const char* host_name_characters = "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789.-";

	// min_length..max_length bytes of [A-Za-z0-9_] (nicknames, labels); packet::is_ascii_identifier is this.
	inline bool is_ascii_identifier(const std::string& value, size_t min_length, size_t max_length)
	{
		if (value.size() < min_length || value.size() > max_length)
			return false;

		for (const char character : value) {
			const bool ok = (character >= 'a' && character <= 'z') || (character >= 'A' && character <= 'Z')
				|| (character >= '0' && character <= '9') || character == '_';
			if (!ok)
				return false;
		}
		return true;
	}

	inline bool parse_int(const std::string& text, int64_t& value)
	{
		if (text.empty() || text.size() > 18)
			return false;
		char* end = nullptr;
		errno = 0;
		const long long parsed = std::strtoll(text.c_str(), &end, 10);
		if (errno || !end || *end != '\0')
			return false;
		value = parsed;
		return true;
	}

	inline bool parse_int(const std::string& text, int32_t& value)
	{
		int64_t parsed = 0;
		if (!parse_int(text, parsed) || parsed < INT32_MIN || parsed > INT32_MAX)
			return false;
		value = static_cast<int32_t>(parsed);
		return true;
	}

	inline bool parse_double(const std::string& text, double& value)
	{
		if (text.empty() || text.size() > 24)
			return false;
		char* end = nullptr;
		const double parsed = std::strtod(text.c_str(), &end);
		if (!end || *end != '\0' || !std::isfinite(parsed))
			return false;
		value = parsed;
		return true;
	}

	inline bool parse_float(const std::string& text, float& value)
	{
		if (text.empty() || text.size() > 24)
			return false;
		char* end = nullptr;
		const float parsed = std::strtof(text.c_str(), &end);
		if (!end || *end != '\0' || !std::isfinite(parsed))
			return false;
		value = parsed;
		return true;
	}

	// One row of a name table: parse_enum(names, text, value) finds the exact (case-sensitive) name.
	template<class E>
	struct enum_name_t {
		const char* m_name;
		E m_value;
	};

	template<class E, size_t N>
	bool parse_enum(const enum_name_t<E> (&names)[N], const std::string& text, E& value)
	{
		for (const auto& entry : names) {
			if (text == entry.m_name) {
				value = entry.m_value;
				return true;
			}
		}
		return false;
	}

	/**
	  * "key=value" text, one key per line, '#' starts a comment, blank lines are skipped; key (lower case) and value
	  * are trimmed. on_value(key, value) returns false for a key or value it does not accept. False on the first bad
	  * line, with failure "line N: ...". Used by the .cfg of custom models and the client config.
	  * Optional literal_value_key keeps '#' inside that key's value; full-line comments still apply.
	  */
	template <typename OnValue>
	bool for_each_key_value(std::istream& input, OnValue&& on_value, std::string& failure,
		const char* literal_value_key = nullptr)
	{
		std::string line;
		for (int32_t number = 1; std::getline(input, line); ++number) {
			const size_t comment = line.find('#');
			const size_t raw_equals = line.find('=');
			const bool literal = literal_value_key && raw_equals != std::string::npos
				&& to_lower_ascii(trim(line.substr(0, raw_equals))) == literal_value_key;
			if (comment != std::string::npos && (!literal || comment < raw_equals))
				line.resize(comment);
			line = trim(line);
			if (line.empty())
				continue;

			const size_t equals = line.find('=');
			if (equals == std::string::npos) {
				failure = "line " + std::to_string(number) + ": expected key=value";
				return false;
			}

			const std::string key = to_lower_ascii(trim(line.substr(0, equals)));
			const std::string value = trim(line.substr(equals + 1));
			if (!on_value(key, value)) {
				failure = "line " + std::to_string(number) + ": bad value for '" + key + "'";
				return false;
			}
		}
		return true;
	}
}

#endif
