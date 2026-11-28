#pragma once

#include <filesystem>
#include <map>
#include <string>

namespace settings {
	struct values_t {
		std::map<std::string, std::filesystem::path> m_executables;
		std::string m_address = "127.0.0.1";
		unsigned m_port = 27020;
		std::string m_nickname;
		std::string m_language;
	};
	std::filesystem::path data_directory();
	bool is_valid_nickname(const std::string& nickname);
	values_t load();
	bool save(const values_t& values);
}
