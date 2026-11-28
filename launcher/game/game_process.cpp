#include "game/game_process.hpp"
#include "game/pe_exports.hpp"
#include "app/log.hpp"
#include "platform/wide_text.hpp"

#include <string>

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
	if (m_process && m_terminate_on_close) terminate();
	if (m_process) CloseHandle(m_process);
}

bool game_process::c_process::create(const std::filesystem::path& executable, wchar_t* environment)
{
	if (m_process || !executable.is_absolute()) return false;
	std::wstring command = L"\"" + executable.wstring() + L"\"";
	STARTUPINFOW startup{};
	startup.cb = sizeof(startup);
	PROCESS_INFORMATION process{};
	if (!CreateProcessW(executable.c_str(), command.data(), nullptr, nullptr, FALSE, CREATE_UNICODE_ENVIRONMENT, environment,
		executable.parent_path().c_str(), &startup, &process)) { launcher_log::error("CreateProcessW"); return false; }
	m_process = process.hProcess;
	CloseHandle(process.hThread);
	return true;
}

bool game_process::c_process::load_library(const std::filesystem::path& dll, HANDLE stop, ULONGLONG deadline)
{
	if (!m_process || !dll.is_absolute()) return false;
	uintptr_t load = 0;
	do {
		load = pe::remote_export(m_process, L"kernel32.dll", "LoadLibraryW");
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
	const bool loaded = completed && pe::remote_module(m_process, dll.c_str()) != 0;
	const DWORD module_error = GetLastError();
	if (!loaded) launcher_log::write("ERROR", "DLL load failed or timed out: " + text::to_utf8(dll.filename().wstring())
		+ "; thread result=" + std::to_string(thread_result) + "; module lookup=" + std::to_string(module_error));
	return loaded;
}

void game_process::c_process::terminate()
{
	if (!m_process) return;
	if (WaitForSingleObject(m_process, 0) == WAIT_TIMEOUT) {
		TerminateProcess(m_process, 1);
		WaitForSingleObject(m_process, operation_timeout_ms);
	}
}
