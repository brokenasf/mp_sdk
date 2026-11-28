#include <mp/client/adapter_client.hpp>
#include <mp/adapter/windows_launch.hpp>

#include "../headless_client/endpoint.hpp"

#include <chrono>
#include <cstdlib>
#include <iostream>
#include <thread>

#ifdef _WIN32
#  define WIN32_LEAN_AND_MEAN
#  ifndef NOMINMAX
#    define NOMINMAX
#  endif
#  include <windows.h>
#  include "dx11_chat.hpp"
extern "C" {
__declspec(dllexport) volatile uint8_t mp_sandbox_patch_fixture = 17;
}
#endif

namespace {

std::filesystem::path resource_cache()
{
#ifdef _WIN32
    const auto size = GetEnvironmentVariableW(L"MP_SANDBOX_RESOURCE_CACHE", nullptr, 0);
    if (!size) return {};
    std::wstring value(size, L'\0');
    const auto length = GetEnvironmentVariableW(L"MP_SANDBOX_RESOURCE_CACHE", value.data(), size);
    if (!length || length >= size) return {};
    value.resize(length);
    return value;
#else
    const auto* value = std::getenv("MP_SANDBOX_RESOURCE_CACHE");
    return value ? std::filesystem::u8path(value) : std::filesystem::path{};
#endif
}

int run(const std::filesystem::path& module, const std::string& address, uint16_t port,
        const std::string& nickname, const std::function<bool()>& ready)
{
    using Clock = std::chrono::steady_clock;
    using namespace std::chrono_literals;
    bool joined{}, failed{}, finished{}, resources_ready{};
    mp::ClientCallbacks callbacks;
    callbacks.connected = [&](const mp::SessionInfo& session) {
        joined = true;
        std::cout << "connected as " << session.player << std::endl;
        if (ready && !ready()) failed = true;
    };
    callbacks.error = [&](mp::Error error) {
        failed = true;
        std::cerr << mp::error_message(error) << '\n';
    };
    callbacks.disconnected = [&] { finished = true; };
    auto cache = resource_cache();
    const bool resources = !cache.empty();
    if (resources) {
        callbacks.chat = [](const mp::ChatMessage& message) {
            std::cout << message.sender.nickname << ": " << message.text << std::endl;
        };
    }

    mp::AdapterClient adapter(std::move(callbacks));
    if (adapter.load(std::filesystem::absolute(module)) != MP_OK) {
        std::cerr << adapter.diagnostic() << '\n';
        return 3;
    }
    if (resources) {
        mp::ClientResourceOptions options;
        options.cache_root = std::move(cache);
        options.capabilities = {"keys"};
        options.diagnostic = [](std::string_view detail) { std::cerr << detail << '\n'; };
        options.ready = [&] {
            resources_ready = true;
            std::cout << "resources ready" << std::endl;
        };
        if (!adapter.configure_resources(std::move(options))) return 3;
    }
#ifdef _WIN32
    if (mp_sandbox_patch_fixture != 23) return 3;
    SandboxChat chat(adapter);
    const bool graphical = GetEnvironmentVariableW(L"MP_SANDBOX_DX11_CHAT", nullptr, 0) != 0;
    if (graphical && !chat.start()) return 5;
#endif
    if (!adapter.connect(address, port, nickname)) return 4;

    const auto begin = Clock::now();
    auto previous = begin;
    while (!finished && !failed &&
#ifdef _WIN32
           (graphical || Clock::now() - begin < 16s)) {
        if (graphical && !chat.tick()) break;
#else
           Clock::now() - begin < 16s) {
#endif
        const auto now = Clock::now();
        adapter.tick(static_cast<uint32_t>(std::chrono::duration_cast<std::chrono::milliseconds>(now - previous).count()));
        previous = now;
        std::this_thread::sleep_for(2ms);
    }
    adapter.disconnect();
    const auto deadline = Clock::now() + 1s;
    while (!finished && Clock::now() < deadline) {
        adapter.tick(0);
        std::this_thread::sleep_for(2ms);
    }
    if (adapter.shutdown() != MP_OK) return 5;
#ifdef _WIN32
    if (mp_sandbox_patch_fixture != 17) return 5;
#endif
    return joined && !failed && (!resources || resources_ready) ? 0 : 4;
}



}

#ifdef _WIN32
int wmain(int argc, wchar_t** argv)
{
    const auto launch = mp::parse_adapter_launch(argc, argv);
    if (!launch) return 2;
    return run(launch->module, launch->address, launch->port, launch->nickname,
               [&] { return launch->signal_ready(); });
}
#else
int main(int argc, char** argv)
{
    uint16_t port{};
    if (argc != 5 || !parse_port(argv[3], port)) return 2;
    return run(argv[1], argv[2], port, argv[4], {});
}
#endif
