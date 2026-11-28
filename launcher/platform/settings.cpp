#include "platform/settings.hpp"

#include "app/log.hpp"
#include "platform/wide_text.hpp"

#include <ShlObj.h>

#include <fstream>
#include <system_error>

#include <nlohmann/json.hpp>

namespace {
	constexpr wchar_t k_directory_name[] = L"universal_mp";
	constexpr wchar_t k_file_name[] = L"launcher.json";
#ifdef MP_LAUNCHER_TEST_HOOKS
	std::filesystem::path test_directory;
#endif

}

#ifdef MP_LAUNCHER_TEST_HOOKS
void settings::set_test_data_directory(std::filesystem::path directory)
{
	test_directory = std::move(directory);
}
#endif

std::filesystem::path settings::data_directory()
{
	std::filesystem::path directory;
#ifdef MP_LAUNCHER_TEST_HOOKS
	directory = test_directory;
#endif
	if (directory.empty()) {
		PWSTR roaming = nullptr;
		if (FAILED(SHGetKnownFolderPath(FOLDERID_RoamingAppData, KF_FLAG_CREATE, nullptr, &roaming)))
			return {};
		directory = std::filesystem::path(roaming) / k_directory_name;
		CoTaskMemFree(roaming);
	}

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

	if (const auto games = json.find("executables"); games != json.end() && games->is_object()) {
		for (auto entry = games->begin(); entry != games->end(); ++entry) {
			if (!entry.value().is_string()) continue;
			std::filesystem::path executable = text::to_wide(entry.value().get_ref<const std::string&>());
			if (executable.is_absolute()) values.m_executables.emplace(entry.key(), std::move(executable));
		}
	}
	if (const auto address = string_of("address"); !address.empty()) values.m_address = address;
	if (const auto port = json.find("port"); port != json.end() && port->is_number_unsigned() &&
		port->get<std::uint64_t>() > 0 && port->get<std::uint64_t>() <= 65535)
		values.m_port = port->get<unsigned>();
	if (const auto nickname = string_of("nickname"); is_valid_nickname(nickname))
		values.m_nickname = nickname;
	if (const auto language = string_of("language"); language == "ru" || language == "en")
		values.m_language = language;
	if (const auto allow = json.find("allowSecondGame"); allow != json.end() && allow->is_boolean())
		values.m_allow_second_game = allow->get<bool>();
	return values;
}

bool settings::save(const values_t& values)
{
	const auto directory = data_directory();
	if (directory.empty())
		return false;

	auto executables = nlohmann::json::object();
	for (const auto& [game, path] : values.m_executables)
		executables[game] = text::to_utf8(path.native());
	const nlohmann::json json = {
		{ "executables", std::move(executables) },
		{ "address", values.m_address },
		{ "port", values.m_port },
		{ "nickname", values.m_nickname },
		{ "language", values.m_language },
		{ "allowSecondGame", values.m_allow_second_game },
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
