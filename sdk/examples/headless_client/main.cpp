#include "endpoint.hpp"

#include <mp/client/client_session.hpp>
#include <mp/shared/console/command_line_usage.hpp>

#include <iostream>
#include <thread>

int main(int argc, char** argv)
{
    using namespace std::chrono_literals;
    if (argc < 4 || argc > 5) {
        mp::CommandLineUsage("mp_headless", {"ADDRESS", "PORT", "NICKNAME", "[MESSAGE]"}).print(std::cerr);
        return 2;
    }

    std::uint16_t port;
    if (!parse_port(argv[2], port)) return 2;
    bool finished = false;
    bool joined = false;
    bool failed = false;
    mp::ClientCallbacks callbacks;
    callbacks.connected = [&](const mp::SessionInfo& session) {
        joined = true;
        std::cout << "connected as " << session.player << std::endl;
    };
    callbacks.spawned = [](const mp::PlayerInfo& player) {
        std::cout << "spawn " << player.id << ' ' << player.nickname << '\n';
    };
    callbacks.despawned = [](mp::PlayerId player) {
        std::cout << "despawn " << player << '\n';
    };
    callbacks.chat = [](const mp::ChatMessage& chat) {
        std::cout << chat.sender.nickname << ": " << chat.text << '\n';
    };
    callbacks.error = [&](mp::Error error) {
        failed = true;
        std::cerr << mp::error_message(error) << '\n';
    };
    callbacks.disconnected = [&] { finished = true; };

    mp::ClientSession client(std::move(callbacks));
    if (!client.connect(argv[1], port, argv[3])) return 1;
    const auto begin = std::chrono::steady_clock::now();
    bool sent_chat = false;
    while (!finished && std::chrono::steady_clock::now() - begin < 10s) {
        client.tick();
        if (client.player()) {
            const auto elapsed = std::chrono::duration<float>(std::chrono::steady_clock::now() - begin);
            client.send_state({{elapsed.count(), 0.0f, 0.0f}, 0.0f});
            if (argc == 5 && !sent_chat) {
                sent_chat = client.send_chat(argv[4]);
                failed = failed || !sent_chat;
            }
        }
        std::this_thread::sleep_for(2ms);
    }
    client.disconnect();
    const auto shutdown = std::chrono::steady_clock::now() + 1s;
    while (!finished && std::chrono::steady_clock::now() < shutdown) {
        client.tick();
        std::this_thread::sleep_for(2ms);
    }
    return joined && !failed ? 0 : 1;
}
