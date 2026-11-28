#pragma once
#include <filesystem>
#include <string>

namespace settings {
	struct values_t {
		std::filesystem::path m_install_path;
		std::string m_game_manifest_url =
			"https://pub-903941a2d5164629ad9c6b34954fe409.r2.dev/trilogy/manifest.json";
		std::string m_multiplayer_manifest_url =
			"https://s3.orvex.download/trilogy-mods/manifest.json";
		std::string m_launcher_manifest_url =
			"https://s3.orvex.download/launcher/manifest.json";
		std::string m_nickname;
		std::string m_language;
	};
	std::filesystem::path data_directory();
	bool is_valid_nickname(const std::string& nickname);
	values_t load();
	bool save(const values_t& values);
}
