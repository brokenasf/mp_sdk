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
		bool m_allow_second_game = false;
	};
	std::filesystem::path data_directory();
#ifdef MP_LAUNCHER_TEST_HOOKS
	void set_test_data_directory(std::filesystem::path directory);
#endif
	bool is_valid_nickname(const std::string& nickname);
	values_t load();
	bool save(const values_t& values);
}
