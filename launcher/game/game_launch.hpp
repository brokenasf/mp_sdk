#pragma once

#include <Windows.h>

#include <launch/samp_launch_params.hpp>

#include <filesystem>
#include <functional>
#include <string>
#include <vector>

/**
 * Starting, injecting and waiting for the Arizona SA-MP client in GTA SA DE. The game and the client DLL are taken
 * strictly from the installation folder chosen in the launcher settings. Blocking calls: run them on a worker thread,
 * never on the window thread.
 */
namespace game_launch {
	inline constexpr wchar_t k_game_exe_name[] = L"SanAndreas.exe";
	inline constexpr wchar_t k_client_dll_name[] = L"orvex-client-samp.dll";

	bool is_pe_image(const std::filesystem::path& path, WORD machine);

	// install_root/orvex-client-samp.dll when it is a regular file and a PE x64 image, otherwise an empty path.
	std::filesystem::path find_client_dll(const std::filesystem::path& install_root);

	std::vector<DWORD> find_running_games(const wchar_t* exe_name = k_game_exe_name);
	// Ends the given SanAndreas.exe processes; false if any is left.
	bool terminate_games(const std::vector<DWORD>& process_ids, const wchar_t* exe_name = k_game_exe_name);

	enum class e_stage { starting, injecting, in_game };

	/**
	 * Starts the game, loads the client DLL from the installation folder, passes it the OLS1 launch parameters and
	 * waits until the game exits. on_stage is called from this thread. Returns an empty string when the game ran and
	 * exited, otherwise the error code shown by the page: create_process, inject_failed, client_unloaded, game_exited.
	 */
	std::string run(const std::filesystem::path& game_path, const std::filesystem::path& dll_path,
		const samp_launch::values_t& values, const std::function<void(e_stage)>& on_stage);
}
