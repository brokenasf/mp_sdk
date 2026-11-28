#pragma once

#include <mp/client/client_export.hpp>
#include <mp/client/client_session.hpp>
#include <mp/runtime/result.h>

#include <filesystem>
#include <deque>

namespace mp {

// Construct, drive and destroy on a single owner thread. Callbacks must not
// reenter lifecycle methods. The path must identify a trusted local module.
class MP_CLIENT_API AdapterClient {
public:
    explicit AdapterClient(ClientCallbacks callbacks = {}, PacketRegistry packets = {});
    ~AdapterClient();

    mp_result load(const std::filesystem::path& path);
    // Configure after load and before connect.
    bool configure_log(const std::filesystem::path& path, bool trace_packets = false);
    bool configure_resources(ClientResourceOptions options);
    bool resources_ready() const noexcept;
    std::uint64_t resource_bytes_received() const noexcept;
    std::optional<std::string_view> resource_file(std::string_view resource, std::string_view path) const;
    bool dispatch_key(std::string_view key);
    // Uses the player-only death contract of ClientSession.
    bool notify_death(EntityId entity);
    // Use a numeric IPv4 address. Resolve hostnames before entering the game loop.
    bool connect(const std::string& address, std::uint16_t port, std::string nickname);
    void tick(std::uint32_t elapsed_ms);
    bool send_chat(std::string_view text);
    // One tracked submission at a time. Consume its result before submitting again.
    bool submit_chat(std::string_view text);
    std::optional<ChatResult> take_chat_result() noexcept;
    bool chat_available() const noexcept;
    std::uint64_t chat_generation() const noexcept;
    // Borrowed until the next tick, connect, disconnect or shutdown.
    const std::deque<ChatMessage>& chat_history() const noexcept;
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
