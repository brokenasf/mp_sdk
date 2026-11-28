#include "check.hpp"
#include "client_adapter.h"

#include <windows.h>

#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <map>
#include <optional>
#include <source_location>
#include <thread>

namespace {
using namespace std::chrono_literals;

struct Actor {
    mp_adapter_state state{};
    gta6_handle vehicle{};
    std::uint8_t seat{};
    bool animate{};
    bool authority{};
};

struct Game {
    mp_adapter_state player{{0, 0, 0}, {0, 0, 0, 1}};
    std::map<gta6_handle, Actor> actors;
    std::optional<gta6_seat_input> input;
    std::string chat;
    gta6_handle car{};
    Actor local;
    bool world_ready{true};
    bool population_suppressed{};
    bool released{};
    unsigned denied{};
    unsigned delayed_vehicle_load{2};
    unsigned delayed_player_load{};
    unsigned local_resets{};

    gta6_game_v1 bridge()
    {
        return {sizeof(gta6_game_v1), this,
            [](void* context) -> int {
                return static_cast<Game*>(context)->world_ready ? GTA6_GAME_READY : GTA6_GAME_PENDING;
            },
            [](void* context) -> int {
                static_cast<Game*>(context)->population_suppressed = true;
                return GTA6_GAME_READY;
            },
            [](void*) -> gta6_handle { return 1; },
            [](void* context, std::uint32_t id, const mp_adapter_state* state, gta6_handle* handle) -> int {
                auto& game = *static_cast<Game*>(context);
                if (game.delayed_player_load) {
                    --game.delayed_player_load;
                    return GTA6_GAME_PENDING;
                }
                *handle = std::uint64_t{id} + 1;
                game.actors[*handle].state = *state;
                return GTA6_GAME_READY;
            },
            [](void* context, std::uint32_t id, std::uint64_t model,
                const mp_adapter_state* state, gta6_handle* handle) -> int {
                auto& game = *static_cast<Game*>(context);
                CHECK(model == 0x1234567887654321);
                if (game.delayed_vehicle_load) {
                    --game.delayed_vehicle_load;
                    return GTA6_GAME_PENDING;
                }
                *handle = game.car = std::uint64_t{id} + 1;
                game.actors[*handle].state = *state;
                return GTA6_GAME_READY;
            },
            [](void* context, std::uint32_t, gta6_handle handle) {
                auto& game = *static_cast<Game*>(context);
                if (handle == game.car) game.car = 0;
                if (handle) CHECK(game.actors.erase(handle) == 1);
            },
            [](void* context, gta6_handle handle, mp_adapter_state* state) -> int {
                auto& game = *static_cast<Game*>(context);
                *state = handle == 1 ? game.player : game.actors.at(handle).state;
                return GTA6_GAME_READY;
            },
            [](void* context, gta6_handle handle, const mp_adapter_state* state) {
                auto& game = *static_cast<Game*>(context);
                if (handle == 1) {
                    game.player = *state;
                    ++game.local_resets;
                } else {
                    auto& actor = game.actors.at(handle);
                    CHECK(!actor.vehicle && !actor.authority);
                    actor.state = *state;
                }
            },
            [](void* context, gta6_handle player, gta6_handle vehicle, std::uint8_t seat, int animate) -> int {
                auto& game = *static_cast<Game*>(context);
                auto& actor = player == 1 ? game.local : game.actors.at(player);
                actor.vehicle = vehicle;
                actor.seat = seat;
                actor.animate = animate != 0;
                return GTA6_GAME_READY;
            },
            [](void* context, gta6_handle vehicle, int value) {
                static_cast<Game*>(context)->actors.at(vehicle).authority = value != 0;
            },
            [](void* context, gta6_seat_input* result) -> int {
                auto& game = *static_cast<Game*>(context);
                if (!game.input) return 0;
                *result = *game.input;
                game.input.reset();
                return 1;
            },
            [](void* context) { ++static_cast<Game*>(context)->denied; },
            [](void* context, char* output, std::uint32_t capacity) -> std::uint32_t {
                auto& chat = static_cast<Game*>(context)->chat;
                CHECK(chat.size() <= capacity);
                const auto size = static_cast<std::uint32_t>(chat.size());
                std::memcpy(output, chat.data(), size);
                chat.clear();
                return size;
            },
            nullptr,
            [](void* context) { static_cast<Game*>(context)->released = true; }
        };
    }
};

struct Client {
    Client(const gta6_client_v1& api, std::uint16_t port, const char* name, const wchar_t* cache)
        : api(api)
    {
        const auto bridge = game.bridge();
        const gta6_client_options options{"127.0.0.1", port, name, cache, nullptr};
        CHECK(api.start(&bridge, &options, &context) == MP_OK);
    }
    ~Client() { api.stop(context); }
    void tick()
    {
        const auto result = api.tick(context);
        CHECK(result != GTA6_GAME_FAILED);
        ready = result == GTA6_GAME_READY;
    }
    Game game;
    const gta6_client_v1& api;
    void* context{};
    bool ready{};
};
}

void test_game_bridge(std::uint16_t port, const char* module_path)
{
    const auto module = LoadLibraryW(std::filesystem::u8path(module_path).c_str());
    CHECK(module);
    const auto query = reinterpret_cast<gta6_client_query_fn>(GetProcAddress(module, "gta6_client_query"));
    CHECK(query);
    const gta6_client_v1* api{};
    CHECK(query(GTA6_CLIENT_ABI_V1, &api) == MP_OK && api);
    {
        Client alice(*api, port, "game-alice", L"alice-cache");
        Client bob(*api, port, "game-bob", L"bob-cache");
        alice.game.player.position[0] = 1.0f;
        bob.game.delayed_player_load = 4;
        const auto wait = [&](auto until, Client* late = nullptr,
                              std::source_location from = std::source_location::current()) {
            const auto deadline = std::chrono::steady_clock::now() + 5s;
            while (!until() && std::chrono::steady_clock::now() < deadline) {
                alice.tick();
                bob.tick();
                if (late) late->tick();
                std::this_thread::sleep_for(2ms);
            }
            if (!until()) {
                std::cerr << "Timed out at " << from.file_name() << ':' << from.line() << '\n';
                std::exit(1);
            }
        };
        wait([&] { return alice.ready && bob.ready && alice.game.actors.size() == 1 && bob.game.actors.size() == 1; });
        CHECK(alice.game.population_suppressed && bob.game.population_suppressed);
        CHECK(!alice.game.local_resets && !bob.game.local_resets);
        wait([&] { return bob.game.actors.begin()->second.state.position[0] > 0.9f; });

        alice.game.player.position[0] = 2.0f;
        alice.game.player.rotation[2] = 1.0f;
        alice.game.player.rotation[3] = 0.0f;
        alice.game.player.velocity[0] = 1.0f;
        alice.game.player.animation = 3;
        wait([&] {
            const auto& state = bob.game.actors.begin()->second.state;
            return state.position[0] > 1.9f && std::abs(state.rotation[2]) > 0.9f &&
                   state.velocity[0] > 0.9f && state.animation == 3;
        });

        alice.game.chat = "/testteleport";
        wait([&] {
            return alice.game.local_resets == 1 && alice.game.player.position[0] == 1.0f &&
                   bob.game.actors.size() == 1 && bob.game.actors.begin()->second.state.position[0] < 1.1f;
        });
        bob.game.chat = "/veh";
        wait([&] { return alice.game.car && bob.game.car; });
        alice.game.input = gta6_seat_input{alice.game.car, 0, 1};
        wait([&] { return alice.game.local.vehicle == alice.game.car; });
        CHECK(alice.game.local.animate && alice.game.actors.at(alice.game.car).authority);
        bob.game.input = gta6_seat_input{bob.game.car, 1, 1};
        wait([&] { return bob.game.local.vehicle == bob.game.car; });
        CHECK(bob.game.local.seat == 1 && bob.game.local.animate);
        CHECK(!bob.game.actors.at(bob.game.car).authority);
        alice.game.actors.at(alice.game.car).state.position[0] = 3.0f;
        wait([&] { return bob.game.actors.at(bob.game.car).state.position[0] > 2.5f; });
        {
            Client late(*api, port, "game-late", L"late-cache");
            unsigned occupied{};
            wait([&] {
                occupied = 0;
                if (!late.game.car) return false;
                for (const auto& [handle, actor] : late.game.actors) {
                    if (actor.vehicle != late.game.car) continue;
                    CHECK(!actor.animate);
                    ++occupied;
                }
                return occupied == 2;
            }, &late);
        }
        alice.game.input = gta6_seat_input{alice.game.car, 0, 0};
        wait([&] { return alice.game.local.vehicle == 0; });
        CHECK(alice.game.local.animate && !alice.game.actors.at(alice.game.car).authority);
        api->stop(alice.context);
        alice.context = nullptr;
        CHECK(alice.game.released && alice.game.actors.empty());
        const auto deadline = std::chrono::steady_clock::now() + 5s;
        while (bob.game.actors.size() > 1 && std::chrono::steady_clock::now() < deadline) {
            bob.tick();
            std::this_thread::sleep_for(2ms);
        }
        CHECK(bob.game.actors.size() == 1 && bob.game.car);
    }
    FreeLibrary(module);
}

void test_launcher_bridge(const char* module_path, const char* event_name)
{
    const auto module = LoadLibraryW(std::filesystem::u8path(module_path).c_str());
    CHECK(module);
    const auto initialize = reinterpret_cast<DWORD (WINAPI*)(void*)>(GetProcAddress(module, "OrvexInitialize"));
    const auto tick = reinterpret_cast<gta6_launcher_tick_fn>(GetProcAddress(module, "gta6_launcher_tick"));
    const auto stop = reinterpret_cast<gta6_launcher_stop_fn>(GetProcAddress(module, "gta6_launcher_stop"));
    CHECK(initialize && tick && stop);
    const auto wide_event_name = std::filesystem::u8path(event_name).wstring();
    const auto event = CreateEventW(nullptr, TRUE, FALSE, wide_event_name.c_str());
    CHECK(event && GetLastError() != ERROR_ALREADY_EXISTS);
    Game game;
    game.world_ready = false;
    const auto bridge = game.bridge();
    DWORD launch_version = 1;
    CHECK(initialize(&launch_version) == MP_OK);
    CHECK(tick(&bridge, L"launcher-cache", L"launcher-client.log") == GTA6_GAME_PENDING);
    CHECK(WaitForSingleObject(event, 0) == WAIT_TIMEOUT && !game.population_suppressed);
    game.world_ready = true;
    const auto deadline = std::chrono::steady_clock::now() + 5s;
    for (;;) {
        const auto status = tick(&bridge, L"launcher-cache", L"launcher-client.log");
        CHECK(status != GTA6_GAME_FAILED);
        if (status == GTA6_GAME_READY) break;
        CHECK(WaitForSingleObject(event, 0) == WAIT_TIMEOUT);
        CHECK(std::chrono::steady_clock::now() < deadline);
        std::this_thread::sleep_for(2ms);
    }
    CHECK(WaitForSingleObject(event, 0) == WAIT_OBJECT_0 && game.population_suppressed);
    stop();
    CHECK(game.released);
    CloseHandle(event);
    FreeLibrary(module);
}
