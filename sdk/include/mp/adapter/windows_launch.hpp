#pragma once

#ifdef _WIN32

#include <mp/client/client_export.hpp>

#include <cstdint>
#include <filesystem>
#include <optional>
#include <string>

namespace mp {

inline constexpr wchar_t adapter_address_env[] = L"ORVEX_MP_ADDRESS";
inline constexpr wchar_t adapter_port_env[] = L"ORVEX_MP_PORT";
inline constexpr wchar_t adapter_nickname_env[] = L"ORVEX_MP_NICKNAME";

struct AdapterConnection {
    std::string address;
    std::uint16_t port{};
    std::string nickname;
};

struct AdapterLaunch {
    std::filesystem::path module;
    std::string address;
    std::uint16_t port{};
    std::string nickname;
};

// Read the per-process launch settings used by injected adapters.
MP_CLIENT_API std::optional<AdapterConnection> read_adapter_connection();

// Standalone host syntax: <exe> <module> <ipv4> <port> <nickname>.
MP_CLIENT_API std::optional<AdapterLaunch> parse_adapter_launch(int argc, const wchar_t* const* argv);

}

#endif
