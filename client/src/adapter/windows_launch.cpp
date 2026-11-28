#include <mp/adapter/windows_launch.hpp>
#include <mp/shared/types/ipv4.hpp>
#include <mp/shared/types/limits.hpp>

#include <charconv>
#include <string_view>

#define WIN32_LEAN_AND_MEAN
#include <windows.h>

namespace mp {
namespace {

std::string utf8(const wchar_t* value)
{
    const auto size = WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, value, -1, nullptr, 0, nullptr, nullptr);
    if (size <= 1) return {};
    std::string result(static_cast<std::size_t>(size), '\0');
    if (!WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, value, -1, result.data(), size, nullptr, nullptr)) return {};
    result.pop_back();
    return result;
}

}

bool AdapterLaunch::signal_ready() const noexcept
{
    if (ready_event.empty()) return true;
    const auto event = OpenEventW(EVENT_MODIFY_STATE, FALSE, ready_event.c_str());
    if (!event) return false;
    const bool signaled = SetEvent(event) != 0;
    CloseHandle(event);
    return signaled;
}

std::optional<AdapterLaunch> parse_adapter_launch(int argc, const wchar_t* const* argv)
{
    if (!argv || (argc != 5 && argc != 7)) return std::nullopt;
    for (int index = 1; index < argc; ++index)
        if (!argv[index] || !*argv[index]) return std::nullopt;

    AdapterLaunch launch;
    launch.address = utf8(argv[2]);
    launch.nickname = utf8(argv[4]);
    if (!is_ipv4_address(launch.address) || launch.nickname.empty() || launch.nickname.size() > max_nickname_bytes)
        return std::nullopt;

    const auto port = utf8(argv[3]);
    const auto end = port.data() + port.size();
    const auto parsed = std::from_chars(port.data(), end, launch.port);
    if (parsed.ec != std::errc{} || parsed.ptr != end || !launch.port) return std::nullopt;

    std::error_code path_error;
    launch.module = std::filesystem::absolute(argv[1], path_error);
    if (path_error || !launch.module.is_absolute()) return std::nullopt;

    if (argc == 7) {
        const std::wstring_view event(argv[6]);
        constexpr std::wstring_view prefix = adapter_ready_event_prefix;
        if (std::wstring_view(argv[5]) != L"--ready-event" || event.size() <= prefix.size() ||
            event.size() > 128 || event.substr(0, prefix.size()) != prefix) return std::nullopt;
        launch.ready_event = event;
    }
    return launch;
}

}
