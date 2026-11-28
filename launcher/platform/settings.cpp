#include "platform/settings.hpp"

#include "app/log.hpp"
#include "platform/wide_text.hpp"

#include <ShlObj.h>

#include <fstream>
#include <system_error>

#include <nlohmann/json.hpp>

namespace {
	constexpr wchar_t k_directory_name[] = L"orvex-rp";
	constexpr wchar_t k_file_name[] = L"launcher.json";
	constexpr char k_old_multiplayer_manifest_url[] =
		"https://pub-903941a2d5164629ad9c6b34954fe409.r2.dev/trilogy-mods/manifest.json";
	constexpr char k_old_launcher_manifest_url[] =
		"https://pub-903941a2d5164629ad9c6b34954fe409.r2.dev/launcher/manifest.json";
}

std::filesystem::path settings::data_directory()
{
	PWSTR roaming = nullptr;
	if (FAILED(SHGetKnownFolderPath(FOLDERID_RoamingAppData, KF_FLAG_CREATE, nullptr, &roaming)))
		return {};
	std::filesystem::path directory = std::filesystem::path(roaming) / k_directory_name;
	CoTaskMemFree(roaming);

	std::error_code error;
	std::filesystem::create_directories(directory, error);
	return error ? std::filesystem::path{} : directory;
}

bool settings::is_valid_nickname(const std::string& nickname)
{
	constexpr char alphabet[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789_";
	return nickname.size() >= 3 && nickname.size() <= 24 && nickname.find_first_not_of(alphabet) == std::string::npos;
}

settings::values_t settings::load()
{
	values_t values;
	const auto directory = data_directory();
	if (directory.empty())
		return values;

	std::ifstream file(directory / k_file_name, std::ios::binary);
	if (!file)
		return values;

	const auto json = nlohmann::json::parse(file, nullptr, false);
	if (!json.is_object()) {
		launcher_log::write("WARN", "launcher.json is not a JSON object; defaults used.");
		return values;
	}

	const auto string_of = [&](const char* key) {
		const auto found = json.find(key);
		return found != json.end() && found->is_string() ? found->get<std::string>() : std::string{};
	};

	const std::filesystem::path install_path = text::to_wide(string_of("installPath"));
	if (install_path.is_absolute())
		values.m_install_path = install_path;
	if (const auto url = string_of("gameManifestUrl"); url.rfind("https://", 0) == 0)
		values.m_game_manifest_url = url;
	if (const auto url = string_of("multiplayerManifestUrl");
		url.rfind("https://", 0) == 0 && url != k_old_multiplayer_manifest_url)
		values.m_multiplayer_manifest_url = url;
	if (const auto url = json.find("launcherManifestUrl"); url != json.end() && url->is_string()) {
		const auto& address = url->get_ref<const std::string&>();
		if (address.empty() || (address.rfind("https://", 0) == 0 && address != k_old_launcher_manifest_url))
			values.m_launcher_manifest_url = address;
	}
	if (const auto nickname = string_of("nickname"); is_valid_nickname(nickname))
		values.m_nickname = nickname;
	if (const auto language = string_of("language"); language == "ru" || language == "en")
		values.m_language = language;
	return values;
}

bool settings::save(const values_t& values)
{
	const auto directory = data_directory();
	if (directory.empty())
		return false;

	const nlohmann::json json = {
		{ "installPath", text::to_utf8(values.m_install_path.wstring()) },
		{ "gameManifestUrl", values.m_game_manifest_url },
		{ "multiplayerManifestUrl", values.m_multiplayer_manifest_url },
		{ "launcherManifestUrl", values.m_launcher_manifest_url },
		{ "nickname", values.m_nickname },
		{ "language", values.m_language },
	};

	const auto path = directory / k_file_name;
	const auto temporary = directory / L"launcher.json.tmp";
	std::ofstream file(temporary, std::ios::binary | std::ios::trunc);
	file << json.dump(2);
	file.close();
	if (!file || !MoveFileExW(temporary.c_str(), path.c_str(), MOVEFILE_REPLACE_EXISTING)) {
		DeleteFileW(temporary.c_str());
		launcher_log::write("ERROR", "Could not write launcher.json.");
		return false;
	}
	return true;
}
