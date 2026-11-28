#pragma once

#include <mp/client/client_session.hpp>
#include <mp/runtime/result.h>

#include <filesystem>

namespace mp {

// Construct, drive and destroy on a single owner thread. Callbacks must not
// reenter lifecycle methods. The path must identify a trusted local module.
class AdapterClient {
public:
    explicit AdapterClient(ClientCallbacks callbacks = {}, PacketRegistry packets = {});
    ~AdapterClient();

    mp_result load(const std::filesystem::path& path);
    // Use a numeric IPv4 address. Resolve hostnames before entering the game loop.
    bool connect(const std::string& address, std::uint16_t port, std::string nickname);
    void tick(std::uint32_t elapsed_ms);
    void disconnect();
    // Drive tick after disconnect for a graceful exit. Shutdown closes any
    // remaining connection immediately. Retry shutdown if stop fails.
    mp_result shutdown();
    const std::string& diagnostic() const noexcept;

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

}
