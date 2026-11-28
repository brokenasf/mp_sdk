#pragma once

#include <Windows.h>

#include <filesystem>
#include <optional>
#include <string>

/**
 * The orvex:// link. Only orvex://play?server=<id> is accepted; it selects the server on the page and never starts the
 * game (the player presses «Play»). The scheme is registered for the current user (HKCU) at every start, with the path of
 * this exe. A link that arrives while a launcher runs is forwarded to its window (WM_COPYDATA, c_window::k_link_copy_data).
 */
namespace protocol_handler {
	inline constexpr wchar_t k_scheme[] = L"orvex";
	inline constexpr wchar_t k_play_host[] = L"play";
	inline constexpr wchar_t k_server_parameter[] = L"server";
	inline constexpr size_t k_max_link_chars = 512;

	// HKCU\Software\Classes\orvex. False (logged) when the registry refuses; the launcher still runs.
	bool register_scheme(const std::filesystem::path& launcher_exe);

	// The server id of a orvex://play?server=<id> link, nullopt for any other link or a bad id.
	std::optional<std::string> parse_play_link(const std::wstring& link);

	// The first command-line argument that is a orvex: link, empty when there is none.
	std::wstring link_from_command_line();

	// Sends a link to the window of a running launcher. False when the window does not take it.
	bool forward_to_window(HWND window, const std::wstring& link);
}
