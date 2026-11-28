#pragma once

#include <Windows.h>

#include <cstdint>

namespace game_process::pe {
	// Accepts a basename or full path. A full path must match the loaded module's path.
	// The process handle needs PROCESS_QUERY_INFORMATION | PROCESS_VM_READ.
	std::uintptr_t remote_module(HANDLE process, const wchar_t* module_or_path);

	// Reads the target image's export table, including named/ordinal DLL forwarders.
	// process needs PROCESS_VM_READ and PROCESS_QUERY_INFORMATION. No target writes.
	// All failures return zero and set GetLastError().
	std::uintptr_t remote_export(HANDLE process, const wchar_t* module, const char* name);
}
