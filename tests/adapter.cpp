#include "check.hpp"

#include <mp/client/adapter_client.hpp>
#include <mp/shared/types/ipv4.hpp>

#ifdef _WIN32
#  include <mp/adapter/windows_launch.hpp>
#endif
#include <mp/server/server_session.hpp>

#include <chrono>
#include <thread>

namespace {

using namespace std::chrono_literals;

template <class Condition, class Step>
void wait_for(Condition condition, Step step)
{
    const auto deadline = std::chrono::steady_clock::now() + 4s;
    while (!condition() && std::chrono::steady_clock::now() < deadline) {
        step();
        std::this_thread::sleep_for(2ms);
    }
    CHECK(condition());
}

void loopback(const std::filesystem::path& path, mp::MovementMode mode, bool supported)
{
    mp::ServerConfig config;
    config.bind = "127.0.0.1";
    config.port = 0;
    config.movement_mode = mode;
    if (mode == mp::MovementMode::input) {
        config.simulate_input = [](const mp::EntityState& state, const mp::InputCommand& command,
                                   std::chrono::milliseconds step, mp::EntityState& next) {
            if (command.bytes.size() != 1 || command.bytes.front() > 1) return false;
            next = state;
            next.velocity[0] = command.bytes.front() ? 5.f : 0.f;
            next.position[0] += next.velocity[0] * std::chrono::duration<float>(step).count();
            return true;
        };
    }
    mp::ServerSession server(config);
    CHECK(server.start());

    mp::PlayerId player{};
    unsigned disconnects{};
    bool rejected{};
    mp::ClientCallbacks callbacks;
    callbacks.connected = [&](const mp::SessionInfo& session) { player = session.player; };
    callbacks.disconnected = [&] { ++disconnects; };
    callbacks.error = [&](mp::Error error) { rejected = error == mp::Error::incompatible_protocol; };
    mp::AdapterClient client(std::move(callbacks));
    CHECK(client.load(path) == MP_OK);
    CHECK(!client.connect("localhost", server.port(), "Adapter"));
    CHECK(client.connect("127.0.0.1", server.port(), "Adapter"));
    const auto step = [&] { server.tick(); client.tick(2); };
    wait_for([&] { return player || rejected; }, step);
    if (supported) {
        CHECK(player && !rejected);
        const auto previous = player;
        const auto entity = server.player_entity(player);
        CHECK(entity);
        CHECK(server.set_player_world(player, 1, {}));
        CHECK(server.create_object(1, {}));
        wait_for([&] {
            const auto current = server.entity(entity);
            return current && current->world == 1 && current->state.position[0] > 0;
        }, step);
        client.disconnect();
        wait_for([&] { return disconnects == 1; }, step);
        player = 0;
        CHECK(client.connect("127.0.0.1", server.port(), "Adapter"));
        wait_for([&] { return player != 0; }, step);
        CHECK(player != previous);
    } else {
        CHECK(rejected && !player);
        wait_for([&] { return disconnects == 1; }, step);
    }
    CHECK(client.shutdown() == MP_OK);
    server.stop();
}

}

int main(int argc, char** argv)
{

    CHECK(mp::is_ipv4_address("127.0.0.1"));
    CHECK(mp::is_ipv4_address("255.0.100.254"));
    for (const auto* invalid : {"localhost", "127.1", "127.0.0.256", "127.0.0.01", "127.0.0.1.",
                                "127..0.1", "127.0.0.-1", " 127.0.0.1", "127.0.0.1:42"})
        CHECK(!mp::is_ipv4_address(invalid));
#ifdef _WIN32
    const wchar_t* launch[] = {L"game.exe", L"adapter file.dll", L"127.0.0.1", L"12345", L"Player",
                               L"--ready-event", L"Local\\mp-adapter-ready-test"};
    const auto parsed = mp::parse_adapter_launch(7, launch);
    CHECK(parsed && parsed->address == "127.0.0.1" && parsed->port == 12345 && parsed->nickname == "Player");
    CHECK(parsed->module.is_absolute() && parsed->module.filename() == L"adapter file.dll");
    CHECK(mp::parse_adapter_launch(5, launch)->signal_ready());
    launch[2] = L"localhost";
    CHECK(!mp::parse_adapter_launch(7, launch));
    launch[2] = L"127.0.0.1";
    launch[6] = L"Local\\unrelated";
    CHECK(!mp::parse_adapter_launch(7, launch));
#endif
    CHECK(argc == 8);
    mp::AdapterClient client;
    CHECK(client.load("relative.dll") == MP_INVALID_ARGUMENT);
    const auto valid = std::filesystem::u8path(argv[1]);
    CHECK(client.load(valid.parent_path() / "file-that-does-not-exist.dll") == MP_RUNTIME_ERROR);
    CHECK(client.load(std::filesystem::u8path(argv[2])) == MP_RUNTIME_ERROR);
    for (int i = 3; i <= 5; ++i)
        CHECK(client.load(std::filesystem::u8path(argv[i])) == MP_INVALID_ARGUMENT);

    CHECK(client.load(std::filesystem::u8path(argv[6])) == MP_BUSY);
    CHECK(client.load(valid) == MP_BUSY);
    CHECK(client.shutdown() == MP_OK);
    CHECK(client.load(valid) == MP_OK);
    CHECK(client.shutdown() == MP_OK);

    loopback(valid, mp::MovementMode::state, true);
    loopback(valid, mp::MovementMode::input, false);
#ifndef _WIN32
    // Windows' Sandbox DLL requires the exported data fixture in its own EXE.
    loopback(std::filesystem::u8path(argv[7]), mp::MovementMode::state, true);
    loopback(std::filesystem::u8path(argv[7]), mp::MovementMode::input, true);
#endif
}
