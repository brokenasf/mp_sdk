#pragma once

#include <Windows.h>

#include <cstdint>
#include <filesystem>
#include <optional>

namespace game_process::pe {
	// Reads PE32/PE32+ bytes without loading the image. Forwarded exports are rejected.
	std::optional<std::uint32_t> disk_export_rva(const std::filesystem::path& path, const char* name);

	// Accepts a basename or full path. A full path must match the loaded module's path.
	// Opens the process with PROCESS_QUERY_INFORMATION | PROCESS_VM_READ.
	std::uintptr_t remote_module(DWORD process_id, const wchar_t* module_or_path);

	// Reads the target image's export table, including named/ordinal DLL forwarders.
	// process needs PROCESS_VM_READ and PROCESS_QUERY_INFORMATION. No target writes.
	// All failures return zero/nullopt and set GetLastError().
	std::uintptr_t remote_export(HANDLE process, DWORD process_id, const wchar_t* module, const char* name);
}
