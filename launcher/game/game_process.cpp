#include "game/game_process.hpp"
#include "game/pe_exports.hpp"
#include "app/log.hpp"
#include "platform/wide_text.hpp"

#include <vector>

namespace {
	constexpr DWORD operation_timeout_ms = 30000;

	DWORD wait_startup(HANDLE operation, HANDLE stop, DWORD timeout_ms)
	{
		const HANDLE handles[] = {operation, stop};
		return WaitForMultipleObjects(2, handles, FALSE, timeout_ms);
	}
}

game_process::c_process::~c_process()
{
	if (m_process) terminate();
	release_params();
	if (m_initialize_thread) CloseHandle(m_initialize_thread);
	if (m_process) CloseHandle(m_process);
}

bool game_process::c_process::create(const std::filesystem::path& executable, const std::wstring& arguments)
{
	if (m_process || !executable.is_absolute()) return false;
	std::wstring command = L"\"" + executable.wstring() + L"\"";
	if (!arguments.empty()) command += L" " + arguments;
	STARTUPINFOW startup{};
	startup.cb = sizeof(startup);
	PROCESS_INFORMATION process{};
	if (!CreateProcessW(executable.c_str(), command.data(), nullptr, nullptr, FALSE, 0, nullptr,
		executable.parent_path().c_str(), &startup, &process)) { launcher_log::error("CreateProcessW"); return false; }
	m_process = process.hProcess;
	CloseHandle(process.hThread);
	m_id = process.dwProcessId;
	return true;
}

bool game_process::c_process::load_library(const std::filesystem::path& dll, HANDLE stop, ULONGLONG deadline)
{
	if (!m_process || !dll.is_absolute()) return false;
	uintptr_t load = 0;
	do {
		load = pe::remote_export(m_process, m_id, L"kernel32.dll", "LoadLibraryW");
		if (load) break;
		if (wait_startup(m_process, stop, 10) != WAIT_TIMEOUT) return false;
	} while (GetTickCount64() < deadline);
	if (!load) { launcher_log::error("Resolve target LoadLibraryW"); return false; }
	if (GetTickCount64() >= deadline) return false;
	const auto text = dll.wstring();
	const SIZE_T size = (text.size() + 1) * sizeof(wchar_t);
	void* remote = VirtualAllocEx(m_process, nullptr, size, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
	if (!remote) { launcher_log::error("VirtualAllocEx DLL path"); return false; }
	SIZE_T written = 0;
	if (!WriteProcessMemory(m_process, remote, text.c_str(), size, &written) || written != size) {
		VirtualFreeEx(m_process, remote, 0, MEM_RELEASE);
		return false;
	}
	HANDLE thread = CreateRemoteThread(m_process, nullptr, 0, reinterpret_cast<LPTHREAD_START_ROUTINE>(load), remote, 0, nullptr);
	if (!thread) { launcher_log::error("CreateRemoteThread LoadLibraryW"); VirtualFreeEx(m_process, remote, 0, MEM_RELEASE); return false; }
	const auto now = GetTickCount64();
	const DWORD remaining = now < deadline ? static_cast<DWORD>(deadline - now) : 0;
	const bool completed = wait_startup(thread, stop, remaining) == WAIT_OBJECT_0;
	DWORD thread_result = STILL_ACTIVE;
	GetExitCodeThread(thread, &thread_result);
	CloseHandle(thread);
	// A timed-out target may still read the path; the caller terminates this failed launch before releasing its memory.
	if (completed) VirtualFreeEx(m_process, remote, 0, MEM_RELEASE);
	const bool loaded = completed && pe::remote_module(m_id, dll.c_str()) != 0;
	const DWORD module_error = GetLastError();
	if (!loaded) launcher_log::write("ERROR", "DLL load failed or timed out: " + text::to_utf8(dll.filename().wstring())
		+ "; thread result=" + std::to_string(thread_result) + "; module lookup=" + std::to_string(module_error));
	return loaded;
}

bool game_process::c_process::start_initialize(const std::filesystem::path &dll, const void *params, size_t size,
                                               const char *export_name)
{
	if (m_initialize_thread || !params || !size || !export_name || !*export_name)
        return false;
    const auto rva = pe::disk_export_rva(dll, export_name);
	const uintptr_t module = pe::remote_module(m_id, dll.c_str());
	if (!rva || !module)
    {
        launcher_log::error("Resolve client initializer");
        return false;
    }
	m_params = VirtualAllocEx(m_process, nullptr, size, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
	if (!m_params) return false;
	m_params_size = size;
	SIZE_T written = 0;
	if (!WriteProcessMemory(m_process, m_params, params, size, &written) || written != size) { release_params(); return false; }
	m_initialize_thread = CreateRemoteThread(m_process, nullptr, 0,
		reinterpret_cast<LPTHREAD_START_ROUTINE>(module + *rva), m_params, 0, nullptr);
	if (!m_initialize_thread) { release_params(); return false; }
	return true;
}

bool game_process::c_process::wait_initialize(DWORD timeout_ms, DWORD expected_result, HANDLE stop)
{
	if (!m_initialize_thread || wait_startup(m_initialize_thread, stop, timeout_ms) != WAIT_OBJECT_0) {
		launcher_log::write("ERROR", "Client initialization did not finish before its deadline.");
		return false;
	}
	DWORD result = 0;
	const bool valid = GetExitCodeThread(m_initialize_thread, &result) && result == expected_result;
	release_params();
	if (!valid) launcher_log::write("ERROR", "Client initialization returned " + std::to_string(result));
	return valid;
}

std::string game_process::c_process::wait(bool monitor_initialize)
{
	HANDLE handles[] = { m_process, m_initialize_thread };
	const DWORD result = WaitForMultipleObjects(monitor_initialize && m_initialize_thread ? 2 : 1, handles, FALSE, INFINITE);
	if (result == WAIT_OBJECT_0) { release_params(); return {}; }
	terminate();
	return result == WAIT_OBJECT_0 + 1 ? "client_unloaded" : "game_exited";
}

void game_process::c_process::release_params()
{
	if (!m_params) return;
	if (WaitForSingleObject(m_process, 0) != WAIT_OBJECT_0 &&
		(!m_initialize_thread || WaitForSingleObject(m_initialize_thread, 0) == WAIT_OBJECT_0)) {
		std::vector<uint8_t> zeros(m_params_size);
		SIZE_T written = 0;
		WriteProcessMemory(m_process, m_params, zeros.data(), zeros.size(), &written);
		VirtualFreeEx(m_process, m_params, 0, MEM_RELEASE);
	}
	m_params = nullptr;
	m_params_size = 0;
}

void game_process::c_process::terminate()
{
	if (!m_process) return;
	if (WaitForSingleObject(m_process, 0) == WAIT_TIMEOUT) {
		TerminateProcess(m_process, 1);
		WaitForSingleObject(m_process, operation_timeout_ms);
	}
	release_params();
}
