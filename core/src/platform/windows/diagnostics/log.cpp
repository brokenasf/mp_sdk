#if defined(_WIN32) && defined(MP_GAME_BUILD)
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

#else

#include "log.hpp"

#include <utility>

namespace mp {
namespace {

constexpr std::size_t max_queued_lines = 1024;
constexpr std::size_t max_message_bytes = 2048;

}

Log::~Log() { close(); }

bool Log::open(const std::filesystem::path& path)
{
    close();
    std::lock_guard<std::mutex> lock(mutex_);
    file_.clear();
    file_.open(path, std::ios::out | std::ios::trunc);
    if (!file_) return false;
    closing_ = false;
    if (mode_ == Mode::background) {
        try {
            writer_ = std::thread([this] { drain(); });
        } catch (...) {
            file_.close();
            return false;
        }
    }
    opened_ = true;
    return true;
}

void Log::close() noexcept
{
    {
        std::lock_guard<std::mutex> lock(mutex_);
        if (!opened_) return;
        opened_ = false;
        if (mode_ == Mode::synchronous) {
            file_.close();
            return;
        }
        closing_ = true;
    }
    ready_.notify_one();
    writer_.join();
    file_.close();
}

void Log::write(std::string_view source, std::string_view message, std::string_view detail) noexcept
{
    try {
        std::lock_guard<std::mutex> lock(mutex_);
        if (!opened_) return;
        if (lines_.size() >= max_queued_lines) {
            ++dropped_;
            return;
        }
        std::string line;
        const auto append = [&](std::string_view text) {
            for (char c : text.substr(0, max_message_bytes))
                line.push_back(static_cast<unsigned char>(c) < ' ' || c == '\x7f' ? ' ' : c);
        };
        if (!source.empty()) line.append("[").append(source).append("] ");
        append(message);
        if (!detail.empty()) {
            line.push_back(' ');
            append(detail);
        }
        if (mode_ == Mode::synchronous) {
            file_ << line << '\n';
            file_.flush();
            return;
        }
        lines_.push_back(std::move(line));
    } catch (...) {
        return;
    }
    ready_.notify_one();
}

void Log::drain()
{
    std::deque<std::string> batch;
    for (;;) {
        std::size_t dropped;
        {
            std::unique_lock<std::mutex> lock(mutex_);
            ready_.wait(lock, [this] { return closing_ || !lines_.empty(); });
            if (closing_ && lines_.empty() && !dropped_) return;
            lines_.swap(batch);
            dropped = std::exchange(dropped_, 0);
        }
        for (const auto& line : batch) file_ << line << '\n';
        if (dropped) file_ << "[log] dropped " << dropped << " lines\n";
        batch.clear();
        file_.flush();
    }
}

}

#endif
