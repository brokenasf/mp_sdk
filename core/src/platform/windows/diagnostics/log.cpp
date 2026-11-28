#include "mp_runtime.h"
#include "platform/windows/diagnostics/log.hpp"
#include "platform/windows/module.hpp"

#include <cstdio>
#include <cwchar>

namespace {
SRWLOCK lock = SRWLOCK_INIT;
HANDLE log_file = INVALID_HANDLE_VALUE;
}

namespace mp::windows {
bool make_log_path(const wchar_t* directory, const wchar_t* filename,
                   wchar_t* path, size_t capacity)
{
    if (directory && *directory) {
        if (wcslen(directory) + wcslen(filename) + 2 > capacity) return false;
        return swprintf_s(path, capacity, L"%ls\\%ls", directory, filename) > 0;
    }

    const DWORD length = GetModuleFileNameW(module, path, static_cast<DWORD>(capacity));
    if (!length || length >= capacity) return false;
    wchar_t* separator = wcsrchr(path, L'\\');
    if (!separator) return false;
    const size_t offset = static_cast<size_t>(separator + 1 - path);
    return wcscpy_s(path + offset, capacity - offset, filename) == 0;
}

bool start_log(const wchar_t* directory)
{
    wchar_t path[32768];
    if (!make_log_path(directory, L"mp_game.log", path, _countof(path))) return false;

    HANDLE file = CreateFileW(path, FILE_APPEND_DATA, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                              nullptr, OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (file == INVALID_HANDLE_VALUE) return false;

    AcquireSRWLockExclusive(&lock);
    log_file = file;
    ReleaseSRWLockExclusive(&lock);
    return true;
}

void stop_log()
{
    AcquireSRWLockExclusive(&lock);
    CloseHandle(log_file);
    log_file = INVALID_HANDLE_VALUE;
    ReleaseSRWLockExclusive(&lock);
}
}

void MP_CALL mp_log(const char* message)
{
    if (!message) return;
    SYSTEMTIME utc{};
    GetSystemTime(&utc);
    char line[2048];
    _snprintf_s(line, _countof(line), _TRUNCATE,
                "%04u-%02u-%02uT%02u:%02u:%02u.%03uZ pid=%lu tid=%lu %.1800s\r\n",
                utc.wYear, utc.wMonth, utc.wDay, utc.wHour, utc.wMinute,
                utc.wSecond, utc.wMilliseconds, GetCurrentProcessId(), GetCurrentThreadId(), message);
    AcquireSRWLockShared(&lock);
    if (log_file != INVALID_HANDLE_VALUE) {
        DWORD written;
        WriteFile(log_file, line, static_cast<DWORD>(strlen(line)), &written, nullptr);
    }
    ReleaseSRWLockShared(&lock);
}
