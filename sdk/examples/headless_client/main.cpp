#include "endpoint.hpp"
#include "../sandbox/movement.hpp"

#include <mp/client/client_session.hpp>
#include <mp/shared/console/command_line_usage.hpp>

#include <algorithm>
#include <iostream>
#include <map>
#include <string_view>
#include <thread>

int main(int argc, char** argv)
{
    using namespace std::chrono_literals;
    const bool sandbox = argc > 1 && std::string_view(argv[1]) == "--sandbox";
    if (sandbox) { --argc; ++argv; }
    if (argc < 4 || argc > 5) {
        mp::CommandLineUsage("mp_headless", {"[--sandbox]", "ADDRESS", "PORT", "NICKNAME", "[MESSAGE]"}).print(std::cerr);
        return 2;
    }

    std::uint16_t port;
    if (!parse_port(argv[2], port)) return 2;
    bool finished = false;
    bool joined = false;
    bool failed = false;
    std::chrono::steady_clock::time_point joined_at;
    mp::ClientCallbacks callbacks;
    callbacks.connected = [&](const mp::SessionInfo& session) {
        joined = true;
        joined_at = std::chrono::steady_clock::now();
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

    std::map<mp::EntityId, mp::Entity> visible;
    mp::EntityCallbacks entities;
    std::chrono::steady_clock::time_point next_input;
    std::uint32_t last_processed{};
    bool sent_rejected_input = false;
    bool corrected = false;
    if (sandbox) {
        entities.simulate_input = sandbox::simulate;
        entities.local_state = [&](const mp::EntityState& state, std::uint32_t processed) {
            last_processed = processed;
            if (!corrected && sent_rejected_input && processed && state.position[0] <= 5 &&
                state.velocity[0] == 0 && state.animation == 0 && processed > 45) {
                corrected = true;
                std::cout << "input settled " << processed << ' ' << state.position[0] << std::endl;
            }
        };
        entities.spawned = [&](const mp::Entity& entity) {
            visible.emplace(entity.id, entity);
            std::cout << "entity spawned " << entity.id << ' '
                      << (entity.kind == mp::EntityKind::player ? "player" : "object") << ' '
                      << entity.state.position[0] << std::endl;
            if (entity.kind == mp::EntityKind::player) {
                std::cout << "animation " << entity.player.nickname << ' ' << entity.state.animation
                          << ' ' << entity.state.position[0] << ' ' << entity.state.velocity[0] << std::endl;
            }
        };
        entities.updated = [&](mp::EntityId id, const mp::EntityState& state) {
            auto& entity = visible.at(id);
            if (entity.kind == mp::EntityKind::player && entity.state.animation != state.animation) {
                std::cout << "animation " << entity.player.nickname << ' ' << state.animation
                          << ' ' << state.position[0] << ' ' << state.velocity[0] << std::endl;
            }
            entity.state = state;
        };
        entities.despawned = [&](mp::EntityId id) {
            visible.erase(id);
            std::cout << "entity despawned " << id << std::endl;
        };
    }
    mp::ClientSession client(std::move(callbacks), {}, std::move(entities));
    if (!client.connect(argv[1], port, argv[3])) return 1;
    const auto begin = std::chrono::steady_clock::now();
    bool sent_chat = false;
    const auto duration = sandbox ? 16s : 10s;
    while (!finished && std::chrono::steady_clock::now() - begin < duration) {
        client.tick();
        if (client.player()) {
            const auto now = std::chrono::steady_clock::now();
            if (sandbox) {
                // Script the same movement through either SDK model.
                const auto elapsed = std::chrono::duration<float>(now - joined_at).count();
                constexpr float move_start = 1.25f;
                constexpr float move_duration = 1.0f;
                constexpr float speed = 5.0f;
                const bool moving = elapsed >= move_start && elapsed < move_start + move_duration;
                mp::EntityState state;
                state.position[0] = speed * std::clamp(elapsed - move_start, 0.0f, move_duration);
                state.velocity[0] = moving ? speed : 0.0f;
                state.animation = moving ? 1 : 0;
                if (client.movement_mode() == mp::MovementMode::state) {
                    failed = !client.send_local_state(state) || failed;
                } else if (now >= next_input) {
                    next_input = now + mp::simulation_step;
                    std::uint8_t action = moving ? 1 : 0;
                    if (!sent_rejected_input && last_processed && elapsed >= move_start + move_duration) {
                        action = 2;
                    }
                    if (client.send_input({{action}}) && action == 2) sent_rejected_input = true;
                }
            } else {
                const auto elapsed = std::chrono::duration<float>(now - begin);
                client.send_state({{elapsed.count(), 0.0f, 0.0f}, 0.0f});
            }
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
