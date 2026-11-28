#include "vehicle_packets.hpp"

#include <mp/adapter/server_adapter.h>
#include <mp/server/server_session.hpp>

#include <windows.h>

#include <algorithm>
#include <atomic>
#include <cerrno>
#include <cmath>
#include <cstdio>
#include <cwchar>
#include <map>
#include <memory>
#include <thread>
#include <utility>

namespace {

using namespace std::chrono_literals;
using Clock = std::chrono::steady_clock;
using namespace gta6;

constexpr auto vehicle_limit = mp::max_visible_objects;
constexpr auto spawn_cooldown = 2s;
constexpr auto driver_interval = 90ms;
constexpr float max_vehicle_speed = 100.0f;
constexpr float max_ped_speed = 18.0f;
constexpr float ped_position_slack = 2.0f;
constexpr float rider_position_limit = 20.0f;
constexpr float seat_distance = 5.0f;

float distance_squared(const std::array<float, 3>& a, const std::array<float, 3>& b)
{
    float result{};
    for (std::size_t i = 0; i < a.size(); ++i) {
        const float delta = a[i] - b[i];
        result += delta * delta;
    }
    return result;
}

struct Car {
    Vehicle descriptor;
    Seats occupancy;
    Clock::time_point last_pose;
    Clock::time_point last_input;
    std::uint32_t sequence{};
};

struct Peer {
    bool ready{};
    bool has_pose{};
    float walk_budget{ped_position_slack};
    Clock::time_point last_spawn{};
    Clock::time_point last_seat{};
    mp::EntityId riding{};
};

class Server {
    class MovementRules final : public mp::ServerRules {
    public:
        explicit MovementRules(Server& server) : server_(server) {}
        bool allow_entity_movement(const mp::PlayerInfo& player, const mp::EntityState* previous,
            const mp::EntityState& proposed, std::chrono::milliseconds elapsed) override;
    private:
        Server& server_;
    };

public:
    Server(mp::ServerConfig config, std::uint64_t model, std::uint8_t seat_count)
        : model_(model), seat_count_(seat_count), position_limit_(config.position_limit),
          session_(std::move(config), std::make_unique<MovementRules>(*this), packets(), callbacks()) {}

    int run(const std::atomic_bool& stopping)
    {
        if (!session_.start()) {
            report_error();
            return 1;
        }
        std::printf("GTA VI server listening on UDP %u\n", static_cast<unsigned>(session_.port()));
        std::fflush(stdout);
        auto next_seat_validation = Clock::now();
        while (!stopping.load(std::memory_order_relaxed)) {
            session_.tick();
            const auto now = Clock::now();
            if (now >= next_seat_validation) {
                release_out_of_world_riders();
                next_seat_validation = now + 50ms;
            }
            std::this_thread::sleep_for(1ms);
        }
        session_.stop();
        return 0;
    }

    bool spawn(mp::PlayerId id)
    {
        const auto it = peers_.find(id);
        const auto player = session_.entity(session_.player_entity(id));
        if (it == peers_.end() || !it->second.ready || !it->second.has_pose || !player) return false;

        const auto now = Clock::now();
        auto& peer = it->second;
        if (now - peer.last_spawn < spawn_cooldown) {
            session_.send_message(id, "Wait before using /veh again.");
            return true;
        }
        peer.last_spawn = now;
        if (cars_.size() >= vehicle_limit) {
            session_.send_message(id, "Vehicle limit reached for this world.");
            return true;
        }
        auto state = player->state;
        state.position[0] += 2.0f;
        state.velocity = {};
        state.animation = 0;
        auto pending = std::map<mp::EntityId, Car>{};
        pending.try_emplace(0);
        auto node = pending.extract(0);
        const auto created = session_.create_object(player->world, state);
        if (!created) {
            session_.send_message(id, "Vehicle could not be created.");
            return true;
        }
        node.key() = created;
        auto& car = cars_.insert(std::move(node)).position->second;
        car.descriptor = {created, static_cast<std::uint32_t>(model_),
                          static_cast<std::uint32_t>(model_ >> 32), seat_count_};
        car.occupancy.entity = created;
        car.occupancy.seat_count = seat_count_;
        car.occupancy.revision = 1;
        broadcast(vehicle, car.descriptor);
        broadcast(seats, car.occupancy);
        return true;
    }

private:
    void report_error() const
    {
        std::fprintf(stderr, "%s\n", session_.diagnostic().c_str());
    }

    mp::PacketRegistry packets()
    {
        mp::PacketRegistry registry;
        const auto incoming = mp::Direction::client_to_server;
        const auto outgoing = mp::Direction::server_to_client;
        add_packet<Ready>(registry, ready, mp::Direction::both,
            [this](mp::PlayerId id, const Ready& message) { on_ready(id, message); });
        add_packet<SeatRequest>(registry, seat_request, incoming,
            [this](mp::PlayerId id, const SeatRequest& request) { on_seat(id, request); });
        add_packet<DriverState>(registry, driver_state, incoming,
            [this](mp::PlayerId id, const DriverState& update) { on_pose(id, update); });
        add_packet<Vehicle>(registry, vehicle, outgoing, [](mp::PlayerId, const Vehicle&) {});
        add_packet<Seats>(registry, seats, outgoing, [](mp::PlayerId, const Seats&) {});
        return registry;
    }

    mp::ServerCallbacks callbacks()
    {
        mp::ServerCallbacks result;
        result.connected = [this](const mp::PlayerInfo& player) { peers_.try_emplace(player.id); };
        result.disconnected = [this](const mp::PlayerInfo& player) {
            const auto it = peers_.find(player.id);
            if (it == peers_.end()) return;
            release_seat(player.id, it->second);
            peers_.erase(it);
        };
        return result;
    }

    template<class T>
    void broadcast(Packet packet, const T& value)
    {
        for (const auto& [id, peer] : peers_)
            if (peer.ready) session_.send_packet(id, packet, value);
    }

    void on_ready(mp::PlayerId id, const Ready& message)
    {
        auto it = peers_.find(id);
        if (it == peers_.end() || it->second.ready || message.version != gta6::protocol_version) return;
        it->second.ready = true;
        session_.send_packet(id, ready, Ready{});
        for (const auto& [entity, car] : cars_) {
            session_.send_packet(id, vehicle, car.descriptor);
            session_.send_packet(id, seats, car.occupancy);
        }
    }

    void change_seat(Car& car, std::size_t seat, mp::PlayerId occupant)
    {
        car.occupancy.occupants[seat] = occupant;
        ++car.occupancy.revision;
        if (seat == 0) {
            ++car.occupancy.driver_generation;
            car.sequence = 0;
            car.last_pose = Clock::now();
            car.last_input = {};
            if (!occupant) {
                const auto current = session_.entity(car.descriptor.entity);
                if (current) {
                    auto state = current->state;
                    state.velocity = {};
                    session_.update_object(car.descriptor.entity, state);
                }
            }
        }
    }

    void release_seat(mp::PlayerId id, Peer& peer)
    {
        if (!peer.riding) return;
        const auto vehicle = cars_.find(std::exchange(peer.riding, 0));
        if (vehicle == cars_.end()) return;
        auto& car = vehicle->second;
        const auto seat = std::find(car.occupancy.occupants.begin(), car.occupancy.occupants.end(), id);
        if (seat == car.occupancy.occupants.end()) return;
        change_seat(car, static_cast<std::size_t>(seat - car.occupancy.occupants.begin()), 0);
        broadcast(seats, car.occupancy);
    }

    void release_out_of_world_riders()
    {
        for (auto& [id, peer] : peers_) {
            if (!peer.riding) continue;
            const auto avatar = session_.entity(session_.player_entity(id));
            const auto object = session_.entity(peer.riding);
            if (!avatar || !object || avatar->world != object->world) release_seat(id, peer);
        }
    }

    void on_seat(mp::PlayerId id, const SeatRequest& request)
    {
        auto peer = peers_.find(id);
        if (peer == peers_.end() || !peer->second.ready) return;
        const auto now = Clock::now();
        const bool too_soon = now - peer->second.last_seat < 100ms;
        peer->second.last_seat = now;
        const auto it = cars_.find(request.entity);
        Seats answer;
        answer.entity = request.entity;
        if (it != cars_.end()) {
            auto& car = it->second;
            if (!too_soon && request.seat < seat_count_ && can_change_seat(id, peer->second, car, request)) {
                change_seat(car, request.seat, request.enter ? id : 0);
                peer->second.riding = request.enter ? request.entity : 0;
                broadcast(seats, car.occupancy);
                answer.accepted = 1;
            }
            const auto accepted = answer.accepted;
            answer = car.occupancy;
            answer.accepted = accepted;
        }
        answer.requester = id;
        answer.request = request.request;
        session_.send_packet(id, seats, answer);
    }

    bool can_change_seat(mp::PlayerId id, const Peer& peer, const Car& car, const SeatRequest& request)
    {
        const auto occupant = car.occupancy.occupants[request.seat];
        if (!request.enter) return peer.riding == request.entity && occupant == id;
        if (peer.riding || occupant) return false;
        const auto player = session_.entity(session_.player_entity(id));
        const auto object = session_.entity(request.entity);
        return player && object && player->world == object->world &&
            distance_squared(player->state.position, object->state.position) <= seat_distance * seat_distance;
    }

    void on_pose(mp::PlayerId id, const DriverState& update)
    {
        const auto it = cars_.find(update.entity);
        if (it == cars_.end()) return;
        auto& car = it->second;
        if (car.occupancy.occupants[0] != id || car.occupancy.driver_generation != update.generation ||
            update.sequence <= car.sequence) return;

        const auto peer = peers_.find(id);
        if (peer == peers_.end() || !peer->second.ready || peer->second.riding != update.entity) return;
        const auto player = session_.entity(session_.player_entity(id));
        const auto old = session_.entity(update.entity);
        if (!player || !old || player->world != old->world) return;

        const auto now = Clock::now();
        if (now - car.last_input < driver_interval) return;
        car.last_input = now;
        const auto& state = update.state;
        const float elapsed = std::min(std::chrono::duration<float>(now - car.last_pose).count(), 0.5f);
        const float travel = 2.0f + max_vehicle_speed * elapsed;
        if (distance_squared(state.position, old->state.position) > travel * travel ||
            distance_squared(state.velocity, {}) > max_vehicle_speed * max_vehicle_speed) return;
        for (const auto value : state.position)
            if (!std::isfinite(value) || std::abs(value) > position_limit_) return;
        float norm{};
        for (const auto value : state.rotation) norm += value * value;
        if (!std::isfinite(norm) || std::abs(norm - 1.0f) > 0.02f ||
            !std::all_of(state.velocity.begin(), state.velocity.end(),
                [](float value) { return std::isfinite(value); })) return;
        if (session_.update_object(update.entity, state)) {
            car.sequence = update.sequence;
            car.last_pose = now;
        }
    }

    std::uint64_t model_;
    std::uint8_t seat_count_;
    float position_limit_;
    std::map<mp::PlayerId, Peer> peers_;
    std::map<mp::EntityId, Car> cars_;
    mp::ServerSession session_;
};

bool Server::MovementRules::allow_entity_movement(const mp::PlayerInfo& player,
    const mp::EntityState* previous, const mp::EntityState& proposed, std::chrono::milliseconds elapsed)
{
    const auto peer = server_.peers_.find(player.id);
    if (peer == server_.peers_.end() || !peer->second.ready) return false;

    // The shared state decoder has already validated the transform and finite values.
    if (peer->second.riding) {
        const auto avatar = server_.session_.entity(server_.session_.player_entity(player.id));
        const auto vehicle = server_.session_.entity(peer->second.riding);
        if (!avatar || !vehicle || avatar->world != vehicle->world ||
            distance_squared(proposed.position, vehicle->state.position) > rider_position_limit * rider_position_limit ||
            distance_squared(proposed.velocity, {}) > max_vehicle_speed * max_vehicle_speed) return false;
        peer->second.walk_budget = ped_position_slack;
    } else {
        if (distance_squared(proposed.velocity, {}) > max_ped_speed * max_ped_speed) return false;
        if (previous) {
            const auto step = std::chrono::duration<float>(elapsed).count();
            const auto reach = std::min(peer->second.walk_budget + max_ped_speed * step,
                                        ped_position_slack + max_ped_speed * 0.5f);
            const auto travel = std::sqrt(distance_squared(proposed.position, previous->position));
            if (travel > reach) return false;
            peer->second.walk_budget = reach - travel;
        }
    }
    peer->second.has_pose = true;
    return true;
}

Server* running_server{};
std::atomic_bool stopping{};

BOOL WINAPI on_console_signal(DWORD signal)
{
    if (signal != CTRL_C_EVENT && signal != CTRL_BREAK_EVENT) return FALSE;
    stopping.store(true, std::memory_order_relaxed);
    return TRUE;
}

mp_result MP_CALL veh(void* context, const mp_lua_value* args, std::uint32_t count,
                      void* writer, mp_lua_results_fn write)
{
    if (count != 1 || args[0].type != MP_LUA_INTEGER || args[0].as.integer <= 0 ||
        args[0].as.integer > UINT32_MAX) return MP_INVALID_ARGUMENT;
    try {
        mp_lua_value result{};
        result.type = MP_LUA_BOOLEAN;
        result.as.boolean = static_cast<Server*>(context)->spawn(static_cast<mp::PlayerId>(args[0].as.integer));
        return write(writer, &result, 1);
    } catch (...) {
        return MP_RUNTIME_ERROR;
    }
}

mp_result MP_CALL start(const mp_server_adapter_host_v1* host, void** context)
{
    if (!host || host->size < sizeof(*host) || !context || !running_server) return MP_INVALID_ARGUMENT;
    *context = running_server;
    const auto result = host->add_capability(host->context, {"gta6_vehicles", 13});
    return result == MP_OK ? host->add_function(host->context, {"veh", 3}, veh) : result;
}

const mp_server_adapter_v1 adapter{
    sizeof(mp_server_adapter_v1), {"gta6", 4}, start, [](void*) {}
};

std::uint64_t number(const wchar_t* text, int base)
{
    if (*text < L'0' || *text > L'9') return 0;
    wchar_t* end{};
    errno = 0;
    const auto value = std::wcstoull(text, &end, base);
    return *end || errno == ERANGE ? 0 : value;
}

}

extern "C" MP_ADAPTER_EXPORT mp_result MP_CALL
mp_server_adapter_query(std::uint32_t version, const mp_server_adapter_v1** result)
{
    if (!result || version != MP_SERVER_ADAPTER_ABI_V1) return MP_INVALID_ARGUMENT;
    *result = &adapter;
    return MP_OK;
}

extern "C" MP_ADAPTER_EXPORT int gta6_run_server(const wchar_t* resource_config, int argc, wchar_t** argv) noexcept
{
    const auto model = argc >= 2 ? number(argv[1], argv[1][0] == L'0' &&
        (argv[1][1] == L'x' || argv[1][1] == L'X') ? 16 : 10) : 0;
    const auto seat_count = argc >= 3 ? number(argv[2], 10) : 0;
    const auto port = argc >= 4 ? number(argv[3], 10) : mp::default_port;
    if (argc < 3 || argc > 4 || !model || !seat_count || seat_count > seat_limit ||
        (argc == 4 && port == 0 && std::wcscmp(argv[3], L"0") != 0) || port > UINT16_MAX) {
        std::fputs("Usage: gta6_server <model-key> <seat-count> [port]\n", stderr);
        return 2;
    }
    try {
        mp::ServerConfig config;
        config.resource_config = resource_config;
        config.port = static_cast<std::uint16_t>(port);
        config.capacity = static_cast<std::uint16_t>(mp::max_visible_players);
        Server server(std::move(config), model, static_cast<std::uint8_t>(seat_count));
        running_server = &server;
        stopping.store(false, std::memory_order_relaxed);
        if (!SetConsoleCtrlHandler(on_console_signal, TRUE)) {
            running_server = nullptr;
            std::fputs("Could not register the server shutdown handler.\n", stderr);
            return 1;
        }
        const auto result = server.run(stopping);
        SetConsoleCtrlHandler(on_console_signal, FALSE);
        running_server = nullptr;
        return result;
    } catch (const std::exception& failure) {
        SetConsoleCtrlHandler(on_console_signal, FALSE);
        running_server = nullptr;
        std::fprintf(stderr, "%s\n", failure.what());
        return 1;
    }
}
