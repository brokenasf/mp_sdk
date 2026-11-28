#include "platform/windows/diagnostics/crash_log.hpp"
#include "platform/windows/diagnostics/log.hpp"
#include "hooking/hook_scope.hpp"
#include <windows.h>

#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>

namespace mp::windows {
}

namespace {
constexpr int max_frames = 32;
constexpr unsigned max_reports = 40;
constexpr unsigned max_reports_per_address = 2;
struct fault_site { void* address; unsigned count; };
fault_site sites[max_reports]{};
SRWLOCK lock = SRWLOCK_INIT;
HANDLE crash_file = INVALID_HANDLE_VALUE;
PVOID handler = nullptr;
unsigned reports = 0;

bool take_site(void* address)
{
    for (auto& site : sites) {
        if (site.count && site.address != address) continue;
        if (site.count == max_reports_per_address) return false;
        site.address = address;
        ++site.count;
        return true;
    }
    return false;
}

bool reportable(DWORD code)
{
    switch (code) {
    case EXCEPTION_ACCESS_VIOLATION:
    case EXCEPTION_IN_PAGE_ERROR:
    case EXCEPTION_ILLEGAL_INSTRUCTION:
    case EXCEPTION_PRIV_INSTRUCTION:
    case EXCEPTION_INT_DIVIDE_BY_ZERO:
    case EXCEPTION_ARRAY_BOUNDS_EXCEEDED:
        return true;
    default:
        return false;
    }
}

void write_line(const char* line)
{
    DWORD written;
    WriteFile(crash_file, line, static_cast<DWORD>(strlen(line)), &written, nullptr);
}

// The x64 unwinder and module-relative locations are adapted from the SA-MP crash logger.
#ifdef _WIN64
int collect_frames(CONTEXT frame, uintptr_t (&frames)[max_frames])
{
    int count = 0;
    __try {
        while (count < max_frames) {
            if (frame.Rip) frames[count++] = frame.Rip;

            const DWORD64 previous_rsp = frame.Rsp;
            DWORD64 image_base = 0;
            const auto function = frame.Rip ? RtlLookupFunctionEntry(frame.Rip, &image_base, nullptr) : nullptr;
            if (function) {
                void* handler_data = nullptr;
                DWORD64 establisher = 0;
                RtlVirtualUnwind(UNW_FLAG_NHANDLER, image_base, frame.Rip, function, &frame,
                                 &handler_data, &establisher, nullptr);
            } else {
                SIZE_T read = 0;
                if (!ReadProcessMemory(GetCurrentProcess(), reinterpret_cast<LPCVOID>(frame.Rsp),
                                       &frame.Rip, sizeof(frame.Rip), &read) || read != sizeof(frame.Rip))
                    break;
                frame.Rsp += sizeof(DWORD64);
            }
            if (!frame.Rip || frame.Rsp <= previous_rsp) break;
        }
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        // An invalid unwind record can abort stack collection without losing the report header.
    }
    return count;
}
#else
int collect_frames(const CONTEXT& context, uintptr_t fault, uintptr_t (&frames)[max_frames])
{
    frames[0] = fault ? fault : context.Eip;
    int count = 1;
    uintptr_t frame = context.Ebp;
    ULONG_PTR stack_low = 0, stack_high = 0;
    GetCurrentThreadStackLimits(&stack_low, &stack_high);
    while (count < max_frames && frame >= context.Esp && frame >= stack_low &&
           frame < stack_high && stack_high - frame >= 2 * sizeof(uintptr_t) &&
           frame % alignof(uintptr_t) == 0) {
        uintptr_t record[2]{};
        SIZE_T read = 0;
        if (!ReadProcessMemory(GetCurrentProcess(), reinterpret_cast<LPCVOID>(frame),
                               record, sizeof(record), &read) || read != sizeof(record) ||
            !record[1]) break;
        frames[count++] = record[1];
        if (record[0] <= frame) break;
        frame = record[0];
    }
    return count;
}
#endif

LONG CALLBACK on_exception(EXCEPTION_POINTERS* info)
{
    const auto code = info->ExceptionRecord->ExceptionCode;
    if (!reportable(code) || !TryAcquireSRWLockExclusive(&lock)) return EXCEPTION_CONTINUE_SEARCH;

    if (crash_file != INVALID_HANDLE_VALUE && reports < max_reports &&
        take_site(info->ExceptionRecord->ExceptionAddress)) {
        ++reports;
        char line[512];
        const auto& context = *info->ContextRecord;
#ifdef _WIN64
        _snprintf_s(line, _countof(line), _TRUNCATE,
                    "first-chance code=0x%08lX address=%p pid=%lu tid=%lu rsp=0x%llX\r\n",
                    code, info->ExceptionRecord->ExceptionAddress, GetCurrentProcessId(),
                    GetCurrentThreadId(), context.Rsp);
#else
        _snprintf_s(line, _countof(line), _TRUNCATE,
                    "first-chance code=0x%08lX address=%p pid=%lu tid=%lu esp=0x%lX\r\n",
                    code, info->ExceptionRecord->ExceptionAddress, GetCurrentProcessId(),
                    GetCurrentThreadId(), context.Esp);
#endif
        write_line(line);

        if (const auto hook = mp::windows::current_hook) {
            _snprintf_s(line, _countof(line), _TRUNCATE, "  hook=%.128s\r\n", hook);
            write_line(line);
        }
#ifdef _WIN64
        _snprintf_s(line, _countof(line), _TRUNCATE,
                    "  rip=0x%llX rax=0x%llX rbx=0x%llX rcx=0x%llX rdx=0x%llX\r\n",
                    context.Rip, context.Rax, context.Rbx, context.Rcx, context.Rdx);
#else
        _snprintf_s(line, _countof(line), _TRUNCATE,
                    "  eip=0x%lX eax=0x%lX ebx=0x%lX ecx=0x%lX edx=0x%lX ebp=0x%lX\r\n",
                    context.Eip, context.Eax, context.Ebx, context.Ecx, context.Edx, context.Ebp);
#endif
        write_line(line);

        uintptr_t frames[max_frames]{};
#ifdef _WIN64
        const int count = collect_frames(context, frames);
#else
        const int count = collect_frames(context,
            reinterpret_cast<uintptr_t>(info->ExceptionRecord->ExceptionAddress), frames);
#endif
        for (int i = 0; i < count; ++i) {
            const auto address = reinterpret_cast<LPCWSTR>(frames[i]);
            HMODULE module = nullptr;
            char path[MAX_PATH]{};
            if (GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS |
                                   GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT, address, &module) &&
                GetModuleFileNameA(module, path, _countof(path))) {
                const auto name = strrchr(path, '\\');
                const auto offset = frames[i] - reinterpret_cast<uintptr_t>(module);
                _snprintf_s(line, _countof(line), _TRUNCATE, "  #%d %s+0x%llX\r\n",
                            i, name ? name + 1 : path, static_cast<unsigned long long>(offset));
            } else {
                _snprintf_s(line, _countof(line), _TRUNCATE, "  #%d 0x%llX\r\n",
                            i, static_cast<unsigned long long>(frames[i]));
            }
            write_line(line);
        }
        write_line("\r\n");
    }
    ReleaseSRWLockExclusive(&lock);
    return EXCEPTION_CONTINUE_SEARCH;
}
}

namespace mp::windows {
bool start_crash_reporting(const wchar_t* directory)
{
    wchar_t path[32768];
    if (!make_log_path(directory, L"mp_game-crashes.log", path, _countof(path))) return false;
    HANDLE file = CreateFileW(path, FILE_APPEND_DATA, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                              nullptr, OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (file == INVALID_HANDLE_VALUE) return false;
    handler = AddVectoredExceptionHandler(1, on_exception);
    if (!handler) {
        CloseHandle(file);
        return false;
    }

    AcquireSRWLockExclusive(&lock);
    crash_file = file;
    reports = 0;
    memset(sites, 0, sizeof(sites));
    ReleaseSRWLockExclusive(&lock);
    return true;
}

bool stop_crash_reporting()
{
    if (!handler) return true;
    if (!RemoveVectoredExceptionHandler(handler)) return false;
    handler = nullptr;

    AcquireSRWLockExclusive(&lock);
    CloseHandle(crash_file);
    crash_file = INVALID_HANDLE_VALUE;
    ReleaseSRWLockExclusive(&lock);
    return true;
}
}
