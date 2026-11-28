#pragma once

#include <condition_variable>
#include <deque>
#include <filesystem>
#include <fstream>
#include <mutex>
#include <string>
#include <string_view>
#include <thread>

namespace mp {

class Log {
public:
    enum class Mode { background, synchronous };
    explicit Log(Mode mode = Mode::background) : mode_(mode) {}
    ~Log();
    Log(const Log&) = delete;
    Log& operator=(const Log&) = delete;

    // The session owner opens and closes the sink. Closing drains the queue.
    bool open(const std::filesystem::path& path);
    void close() noexcept;
    void write(std::string_view source, std::string_view message, std::string_view detail = {}) noexcept;

private:
    void drain();

    const Mode mode_;
    std::ofstream file_;
    std::mutex mutex_;
    std::condition_variable ready_;
    std::deque<std::string> lines_;
    std::size_t dropped_{};
    bool opened_{};
    bool closing_{};
    std::thread writer_;
};

}

#ifdef _WIN32
namespace mp::windows {

bool make_log_path(const wchar_t* directory, const wchar_t* filename, wchar_t* path, std::size_t capacity);
bool start_log(const wchar_t* directory);
void stop_log();

}
#endif
