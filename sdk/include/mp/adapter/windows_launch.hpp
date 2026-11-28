#pragma once

#ifdef _WIN32

#include <cstdint>
#include <filesystem>
#include <optional>
#include <string>

namespace mp {

inline constexpr wchar_t adapter_ready_event_prefix[] = L"Local\\mp-adapter-ready-";

struct AdapterLaunch {
    std::filesystem::path module;
    std::string address;
    std::uint16_t port{};
    std::string nickname;
    std::wstring ready_event;

    // Call after ClientCallbacks::connected. Direct launches have no event.
    bool signal_ready() const noexcept;
};

// Parses the Windows launcher contract. The game owns AdapterClient and
// drives its lifecycle from its existing game or mod entry point.
std::optional<AdapterLaunch> parse_adapter_launch(int argc, const wchar_t* const* argv);

}

#endif
