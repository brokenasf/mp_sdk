#include "game/game_launch.hpp"

#include "game/game_process.hpp"
#include "app/log.hpp"

#include <TlHelp32.h>

#include <cwchar>
#include <fstream>

namespace
{
	// A cold start reads the model catalog and its individual definitions before opening the world.
	constexpr DWORD initialize_timeout_ms = 120000;

	bool read_pe_machine(const std::filesystem::path& path, WORD machine)
	{
		std::ifstream file(path, std::ios::binary);
		if (!file)
			return false;

		IMAGE_DOS_HEADER dos{};
		file.read(reinterpret_cast<char*>(&dos), sizeof(dos));
		if (!file || dos.e_magic != IMAGE_DOS_SIGNATURE || dos.e_lfanew <= 0)
			return false;

		file.seekg(dos.e_lfanew, std::ios::beg);
		DWORD signature = 0;
		IMAGE_FILE_HEADER header{};
		WORD optional_magic = 0;
		file.read(reinterpret_cast<char*>(&signature), sizeof(signature));
		file.read(reinterpret_cast<char*>(&header), sizeof(header));
		file.read(reinterpret_cast<char*>(&optional_magic), sizeof(optional_magic));
		return file && signature == IMAGE_NT_SIGNATURE && header.Machine == machine &&
			optional_magic == (machine == IMAGE_FILE_MACHINE_I386 ? IMAGE_NT_OPTIONAL_HDR32_MAGIC : IMAGE_NT_OPTIONAL_HDR64_MAGIC);
	}
}

bool game_launch::is_pe_image(const std::filesystem::path& path, WORD machine)
{
	return read_pe_machine(path, machine);
}

std::filesystem::path game_launch::find_client_dll(const std::filesystem::path& install_root)
{
	if (install_root.empty())
		return {};
	const auto dll_path = install_root / k_client_dll_name;
	std::error_code error;
	if (!std::filesystem::is_regular_file(dll_path, error) || !is_pe_image(dll_path, IMAGE_FILE_MACHINE_AMD64))
	{
		launcher_log::write("ERROR", "The client DLL is missing from the game installation folder or is not a PE x64 image: "
			+ dll_path.u8string());
		return {};
	}
	return dll_path;
}

std::vector<DWORD> game_launch::find_running_games(const wchar_t* exe_name)
{
	std::vector<DWORD> result;
	HANDLE snapshot = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
	if (snapshot == INVALID_HANDLE_VALUE)
		return result;

	PROCESSENTRY32W entry{};
	entry.dwSize = sizeof(entry);
	if (Process32FirstW(snapshot, &entry))
	{
		do
		{
			if (_wcsicmp(entry.szExeFile, exe_name) == 0)
				result.push_back(entry.th32ProcessID);
		} while (Process32NextW(snapshot, &entry));
	}
	CloseHandle(snapshot);
	return result;
}

bool game_launch::terminate_games(const std::vector<DWORD>& process_ids, const wchar_t* exe_name)
{
	for (const DWORD pid : process_ids)
	{
		HANDLE process = OpenProcess(PROCESS_TERMINATE | SYNCHRONIZE, FALSE, pid);
		if (!process)
		{
			launcher_log::error("OpenProcess(PROCESS_TERMINATE)");
			continue;
		}
		if (!TerminateProcess(process, 1))
			launcher_log::error("TerminateProcess");
		WaitForSingleObject(process, 5000);
		CloseHandle(process);
	}

	if (!find_running_games(exe_name).empty())
	{
		launcher_log::write("ERROR", "The previous game process is still running; refusing to start another copy.");
		return false;
	}
	return true;
}

std::string game_launch::run(const std::filesystem::path& game_path, const std::filesystem::path& dll_path,
	const samp_launch::values_t& values, const std::function<void(e_stage)>& on_stage)
{
	samp_launch::params_t params{};
	if (!samp_launch::write(values, params)) return "bad_response";
	struct erase_t { samp_launch::params_t& params; ~erase_t() { SecureZeroMemory(&params, sizeof(params)); } } erase{ params };
	game_process::c_process process;
	on_stage(e_stage::starting);
	if (!process.create(game_path, L"")) return "create_process";
	on_stage(e_stage::injecting);
	if (!process.load_library(dll_path) || !process.start_initialize(dll_path, &params, sizeof(params), "OrvexSampInitialize"))
		return "inject_failed";
	if (!process.wait_initialize(initialize_timeout_ms, 1))
		return "inject_failed";
	on_stage(e_stage::in_game);
	return process.wait(false);
}
