#include <mp/adapter/windows_launch.hpp>
#include <mp/shared/types/ipv4.hpp>
#include <mp/shared/types/limits.hpp>

#include <charconv>
#include <utility>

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

std::wstring read_environment(const wchar_t* name)
{
    const auto size = GetEnvironmentVariableW(name, nullptr, 0);
    if (!size) return {};
    std::wstring value(size, L'\0');
    const auto length = GetEnvironmentVariableW(name, value.data(), size);
    if (!length || length >= size) return {};
    value.resize(length);
    return value;
}

std::optional<AdapterConnection> parse_connection(const wchar_t* address, const wchar_t* port,
                                                   const wchar_t* nickname)
{
    AdapterConnection connection;
    connection.address = utf8(address);
    connection.nickname = utf8(nickname);
    if (!is_ipv4_address(connection.address) || connection.nickname.empty() ||
        connection.nickname.size() > max_nickname_bytes) return std::nullopt;

    const auto value = utf8(port);
    const auto end = value.data() + value.size();
    const auto parsed = std::from_chars(value.data(), end, connection.port);
    if (parsed.ec != std::errc{} || parsed.ptr != end || !connection.port) return std::nullopt;
    return connection;
}

}

std::optional<AdapterConnection> read_adapter_connection()
{
    const auto address = read_environment(adapter_address_env);
    const auto port = read_environment(adapter_port_env);
    const auto nickname = read_environment(adapter_nickname_env);
    return parse_connection(address.c_str(), port.c_str(), nickname.c_str());
}

std::optional<AdapterLaunch> parse_adapter_launch(int argc, const wchar_t* const* argv)
{
    if (!argv || argc != 5) return std::nullopt;
    for (int index = 1; index < argc; ++index)
        if (!argv[index] || !*argv[index]) return std::nullopt;

    auto connection = parse_connection(argv[2], argv[3], argv[4]);
    if (!connection) return std::nullopt;

    std::error_code path_error;
    auto module = std::filesystem::absolute(argv[1], path_error);
    if (path_error || !module.is_absolute()) return std::nullopt;
    return AdapterLaunch{std::move(module), std::move(connection->address), connection->port,
                         std::move(connection->nickname)};
}

}
