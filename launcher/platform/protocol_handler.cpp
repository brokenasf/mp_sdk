#include "platform/protocol_handler.hpp"

#include "app/log.hpp"
#include "app/window.hpp"
#include "launch/launch_params.hpp"
#include <utilities/wide_text.hpp>

#include <shellapi.h>

#include <cwctype>

namespace {
	bool equals_ignore_case(const std::wstring& a, const std::wstring& b)
	{
		if (a.size() != b.size())
			return false;
		for (size_t i = 0; i < a.size(); ++i) {
			if (std::towlower(a[i]) != std::towlower(b[i]))
				return false;
		}
		return true;
	}

	const std::wstring k_link_prefix = std::wstring(protocol_handler::k_scheme) + L"://";

	bool starts_with_scheme(const std::wstring& link)
	{
		return link.size() >= k_link_prefix.size() && equals_ignore_case(link.substr(0, k_link_prefix.size()), k_link_prefix);
	}
}

bool protocol_handler::register_scheme(const std::filesystem::path& launcher_exe)
{
	const std::wstring root = std::wstring(L"Software\\Classes\\") + k_scheme;
	const std::wstring command = L"\"" + launcher_exe.wstring() + L"\" \"%1\"";

	const auto write_value = [](HKEY key, const wchar_t* name, const std::wstring& value) {
		return RegSetValueExW(key, name, 0, REG_SZ, reinterpret_cast<const BYTE*>(value.c_str()),
			static_cast<DWORD>((value.size() + 1) * sizeof(wchar_t))) == ERROR_SUCCESS;
	};

	HKEY scheme_key = nullptr;
	if (RegCreateKeyExW(HKEY_CURRENT_USER, root.c_str(), 0, nullptr, 0, KEY_WRITE, nullptr, &scheme_key, nullptr) != ERROR_SUCCESS) {
		launcher_log::error("RegCreateKeyExW(orvex)");
		return false;
	}
	bool ok = write_value(scheme_key, nullptr, L"URL:universal_mp");
	ok = write_value(scheme_key, L"URL Protocol", L"") && ok;
	RegCloseKey(scheme_key);

	HKEY command_key = nullptr;
	const std::wstring command_path = root + L"\\shell\\open\\command";
	if (RegCreateKeyExW(HKEY_CURRENT_USER, command_path.c_str(), 0, nullptr, 0, KEY_WRITE, nullptr, &command_key, nullptr)
		!= ERROR_SUCCESS) {
		launcher_log::error("RegCreateKeyExW(orvex command)");
		return false;
	}
	ok = write_value(command_key, nullptr, command) && ok;
	RegCloseKey(command_key);

	if (!ok)
		launcher_log::write("ERROR", "Could not write the orvex:// registration.");
	return ok;
}

std::optional<std::string> protocol_handler::parse_play_link(const std::wstring& link)
{
	if (link.empty() || link.size() > k_max_link_chars || !starts_with_scheme(link))
		return std::nullopt;

	// After "orvex://": the host (must be "play"), "?", then the query. Other parameters are ignored.
	const std::wstring rest = link.substr(k_link_prefix.size());
	const size_t question = rest.find(L'?');
	if (question == std::wstring::npos)
		return std::nullopt;
	std::wstring host = rest.substr(0, question);
	if (!host.empty() && host.back() == L'/')	// browsers may write orvex://play/?server=...
		host.pop_back();
	if (!equals_ignore_case(host, k_play_host))
		return std::nullopt;

	const std::wstring query = rest.substr(question + 1);
	const std::wstring parameter = std::wstring(k_server_parameter) + L"=";
	size_t position = 0;
	while (position <= query.size()) {
		size_t end = query.find(L'&', position);
		if (end == std::wstring::npos)
			end = query.size();
		const std::wstring pair = query.substr(position, end - position);
		if (pair.compare(0, parameter.size(), parameter) == 0) {
			const std::string server_id = text::to_utf8(pair.substr(parameter.size()));
			return launch::is_valid_server_id(server_id) ? std::optional<std::string>(server_id) : std::nullopt;
		}
		position = end + 1;
	}
	return std::nullopt;
}

std::wstring protocol_handler::link_from_command_line()
{
	int argc = 0;
	LPWSTR* argv = CommandLineToArgvW(GetCommandLineW(), &argc);
	if (!argv)
		return {};

	std::wstring result;
	for (int i = 1; i < argc; ++i) {
		if (starts_with_scheme(argv[i])) {
			result = argv[i];
			break;
		}
	}
	LocalFree(argv);
	return result;
}

bool protocol_handler::forward_to_window(HWND window, const std::wstring& link)
{
	if (!window || link.empty() || link.size() > k_max_link_chars)
		return false;

	COPYDATASTRUCT data{};
	data.dwData = c_window::k_link_copy_data;
	data.cbData = static_cast<DWORD>((link.size() + 1) * sizeof(wchar_t));
	data.lpData = const_cast<wchar_t*>(link.c_str());
	// A hung first launcher must not hang the second start: give up after 3 seconds.
	DWORD_PTR result = 0;
	return SendMessageTimeoutW(window, WM_COPYDATA, 0, reinterpret_cast<LPARAM>(&data), SMTO_ABORTIFHUNG, 3000, &result) != 0
		&& result != 0;
}
