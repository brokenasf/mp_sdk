#include "client_adapter.h"
#include "../hooking/hooks/hook_story.hpp"
#include "vehicle_packets.hpp"

#include <mp/adapter/windows_launch.hpp>
#include <mp/client/client_session.hpp>
#include <mp/runtime/lifecycle.h>

#include <windows.h>
#include <shellapi.h>

#include <algorithm>
#include <chrono>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <set>
#include <utility>

namespace {
using namespace gta6;
using Clock = std::chrono::steady_clock;
using namespace std::chrono_literals;

mp_adapter_state state_for_game(const mp::EntityState& value)
{
    mp_adapter_state result{};
    std::copy(value.position.begin(), value.position.end(), result.position);
    std::copy(value.rotation.begin(), value.rotation.end(), result.rotation);
    std::copy(value.velocity.begin(), value.velocity.end(), result.velocity);
    result.animation = value.animation;
    return result;
}

mp::EntityState state_for_network(const mp_adapter_state& value)
{
    mp::EntityState result;
    std::copy_n(value.position, result.position.size(), result.position.begin());
    std::copy_n(value.rotation, result.rotation.size(), result.rotation.begin());
    std::copy_n(value.velocity, result.velocity.size(), result.velocity.begin());
    result.animation = value.animation;
    return result;
}

struct Remote {
    mp::Entity entity;
    gta6_handle handle{};
    bool dirty{true};
    std::optional<bool> authority;
};

struct Placement {
    mp::EntityId entity{};
    gta6_handle vehicle{};
    std::uint8_t seat{};
    bool operator==(const Placement& rhs) const
    {
        return entity == rhs.entity && vehicle == rhs.vehicle && seat == rhs.seat;
    }
};

class Client {
public:
    Client(const gta6_game_v1& game, const gta6_client_options& options)
        : game_(game), address_(options.address), port_(options.port), nickname_(options.nickname),
          session_(client_callbacks(), packets(), entity_callbacks())
    {
        mp::ClientResourceOptions resources;
        resources.cache_root = options.cache_path;
        if (options.log_path) session_.configure_log(options.log_path);
        if (!session_.configure_resources(std::move(resources))) failed_ = true;
    }

    ~Client()
    {
        session_.disconnect();
        session_.tick();
        clear_world();
        if (preparing_) game_.release_world(game_.context);
    }

    int tick()
    {
        if (failed_) return GTA6_GAME_FAILED;
        if (!connecting_) {
            preparing_ = true;
            const auto result = game_.prepare_world(game_.context);
            if (result != GTA6_GAME_READY) return result;
            local_ = game_.local_player(game_.context);
            if (!local_) return GTA6_GAME_PENDING;
            const auto population = game_.suppress_population(game_.context);
            if (population != GTA6_GAME_READY) return population;
            if (!session_.connect(address_, port_, nickname_)) return GTA6_GAME_FAILED;
            connecting_ = true;
        }
        session_.tick();
        if (failed_) return GTA6_GAME_FAILED;
        if (!ready_sent_ && session_.resources_ready() && session_.send_packet(ready, Ready{})) {
            ready_sent_ = true;
            ready_deadline_ = Clock::now() + 5s;
        }
        if (!acknowledged_) {
            failed_ = ready_sent_ && Clock::now() >= ready_deadline_;
            return failed_ ? GTA6_GAME_FAILED : GTA6_GAME_PENDING;
        }
        const auto population = game_.suppress_population(game_.context);
        if (population != GTA6_GAME_READY) return population;
        const auto current_local = game_.local_player(game_.context);
        if (current_local != local_) {
            placed_.erase(local_player_id_);
            animate_seats_.erase(local_player_id_);
            if (pending_request_) {
                pending_request_ = 0;
                game_.seat_denied(game_.context);
            }
            local_ = current_local;
        }
        if (!local_) return GTA6_GAME_PENDING;
        if (local_reset_) {
            place(local_player_id_, local_, {});
            if (failed_) return GTA6_GAME_FAILED;
            if (placed_.count(local_player_id_)) return GTA6_GAME_PENDING;
            game_.apply_state(game_.context, local_, &*local_reset_);
            local_reset_.reset();
            next_publish_ = {};
        }
        spawn_remotes();
        if (failed_) return GTA6_GAME_FAILED;
        apply_seats();
        if (failed_) return GTA6_GAME_FAILED;
        apply_remote_states();
        poll_input();
        publish_state();
        return failed_ ? GTA6_GAME_FAILED : GTA6_GAME_READY;
    }

private:
    mp::ClientCallbacks client_callbacks()
    {
        mp::ClientCallbacks callbacks;
        callbacks.disconnected = [this] { failed_ = true; clear_world(); };
        callbacks.chat = [this](const mp::ChatMessage& message) {
            if (game_.show_chat) game_.show_chat(game_.context,
                message.sender.nickname.data(), static_cast<std::uint32_t>(message.sender.nickname.size()),
                message.text.data(), static_cast<std::uint32_t>(message.text.size()));
        };
        return callbacks;
    }

    mp::EntityCallbacks entity_callbacks()
    {
        mp::EntityCallbacks callbacks;
        callbacks.world_changed = [this](const mp::Entity& local) {
            // Admission has a generic spawn. The prepared guest ped seeds the first pose.
            if (local_player_id_) {
                local_reset_ = state_for_game(local.state);
                animate_seats_.clear();
                if (pending_request_) {
                    pending_request_ = 0;
                    game_.seat_denied(game_.context);
                }
            }
            local_player_id_ = local.player.id;
        };
        callbacks.spawned = [this](const mp::Entity& entity) {
            remotes_.try_emplace(entity.id, Remote{entity});
        };
        callbacks.updated = [this](mp::EntityId id, const mp::EntityState& state) {
            const auto found = remotes_.find(id);
            if (found == remotes_.end()) return;
            found->second.entity.state = state;
            found->second.dirty = true;
        };
        callbacks.despawned = [this](mp::EntityId id) {
            const auto found = remotes_.find(id);
            if (found == remotes_.end()) return;
            remove(found->second);
            remotes_.erase(found);
        };
        return callbacks;
    }

    mp::PacketRegistry packets()
    {
        mp::PacketRegistry registry;
        const auto receive = mp::Direction::server_to_client;
        const auto send = mp::Direction::client_to_server;
        add_packet<Ready>(registry, ready, mp::Direction::both,
            [this](mp::PlayerId, const Ready& reply) {
                acknowledged_ = reply.version == gta6::protocol_version;
                failed_ = !acknowledged_;
            });
        add_packet<Vehicle>(registry, vehicle, receive,
            [this](mp::PlayerId, const Vehicle& reply) { vehicles_[reply.entity] = reply; });
        add_packet<Seats>(registry, seats, receive,
            [this](mp::PlayerId, const Seats& reply) {
                if (reply.seat_count) update_seat_snapshot(reply);
                if (!pending_request_ || reply.requester != local_player_id_ ||
                    reply.request != pending_request_) return;
                pending_request_ = 0;
                if (!reply.accepted) game_.seat_denied(game_.context);
                else animate_seats_.insert(local_player_id_);
            });
        add_packet<SeatRequest>(registry, seat_request, send, [](mp::PlayerId, const SeatRequest&) {});
        add_packet<DriverState>(registry, driver_state, send, [](mp::PlayerId, const DriverState&) {});
        return registry;
    }

    void update_seat_snapshot(const Seats& reply)
    {
        const auto previous = occupancy_.find(reply.entity);
        if (previous != occupancy_.end()) {
            if (reply.revision <= previous->second.revision) return;
            for (std::size_t i = 0; i < reply.seat_count; ++i) {
                const auto old_player = previous->second.occupants[i];
                const auto new_player = reply.occupants[i];
                if (old_player == new_player) continue;
                for (const auto player : {old_player, new_player}) {
                    if (player && player != local_player_id_ && known_players_.count(player))
                        animate_seats_.insert(player);
                }
            }
        }
        occupancy_.insert_or_assign(reply.entity, reply);
    }

    void spawn_remotes()
    {
        for (auto& [id, remote] : remotes_) {
            if (remote.handle) continue;
            const auto state = state_for_game(remote.entity.state);
            const bool is_player = remote.entity.kind == mp::EntityKind::player;
            gta6_handle handle{};
            int result;
            if (is_player) {
                result = game_.spawn_player(game_.context, id, &state, &handle);
            } else {
                const auto descriptor = vehicles_.find(id);
                if (descriptor == vehicles_.end()) continue;
                const auto& car = descriptor->second;
                const auto model = std::uint64_t{car.model_high} << 32 | car.model_low;
                result = game_.spawn_vehicle(game_.context, id, model, &state, &handle);
            }
            if (result != GTA6_GAME_PENDING && (result != GTA6_GAME_READY || !handle)) {
                failed_ = true;
                return;
            }
            if (result != GTA6_GAME_READY) continue;
            remote.handle = handle;
            remote.dirty = false;
        }
    }

    void apply_remote_states()
    {
        const auto driver = placed_.find(local_player_id_);
        for (auto& [id, remote] : remotes_) {
            if (!remote.handle) continue;
            if (remote.entity.kind == mp::EntityKind::player) {
                if (placed_.count(remote.entity.player.id)) continue;
            } else {
                const auto seats = occupancy_.find(id);
                const bool authority = driver != placed_.end() && driver->second.entity == id &&
                    driver->second.seat == 0 && seats != occupancy_.end() &&
                    seats->second.occupants[0] == local_player_id_;
                if (!remote.authority || *remote.authority != authority) {
                    remote.authority = authority;
                    game_.set_vehicle_authority(game_.context, remote.handle, authority);
                }
                if (authority) continue;
            }
            if (!remote.dirty) continue;
            const auto state = state_for_game(remote.entity.state);
            game_.apply_state(game_.context, remote.handle, &state);
            remote.dirty = false;
        }
    }

    void place(mp::PlayerId player, gta6_handle handle, const Placement& desired)
    {
        const auto previous = placed_.find(player);
        if (previous == placed_.end() && !desired.vehicle) return;
        if (previous != placed_.end() && previous->second == desired) return;
        if (!handle) return;
        if (desired.vehicle && std::any_of(placed_.begin(), placed_.end(), [&](const auto& entry) {
                return entry.first != player && entry.second == desired;
            })) return;
        const bool animate = animate_seats_.count(player) != 0;
        const auto result = game_.set_seat(game_.context, handle, desired.vehicle, desired.seat, animate);
        if (result == GTA6_GAME_FAILED) failed_ = true;
        if (result != GTA6_GAME_READY) return;
        if (desired.vehicle) placed_[player] = desired;
        else placed_.erase(player);
        animate_seats_.erase(player);
    }

    void apply_seats()
    {
        std::map<mp::PlayerId, Placement> desired;
        for (const auto& [id, seats] : occupancy_) {
            const auto remote = remotes_.find(id);
            if (remote == remotes_.end() || !remote->second.handle) continue;
            for (std::uint8_t seat = 0; seat < seats.seat_count; ++seat) {
                const auto player = seats.occupants[seat];
                if (player) desired[player] = {id, remote->second.handle, seat};
            }
        }
        const auto detach = [&](mp::PlayerId player, gta6_handle handle) {
            const auto current = placed_.find(player);
            if (current != placed_.end() && current->second != desired[player])
                place(player, handle, {});
        };
        detach(local_player_id_, local_);
        for (const auto& [id, remote] : remotes_) {
            if (remote.entity.kind == mp::EntityKind::player) detach(remote.entity.player.id, remote.handle);
        }
        const auto attach = [&](mp::PlayerId player, gta6_handle handle) {
            // An unfinished exit must complete before this actor can change seats.
            if (!placed_.count(player)) place(player, handle, desired[player]);
        };
        if (failed_) return;
        attach(local_player_id_, local_);
        for (const auto& [id, remote] : remotes_) {
            if (failed_) return;
            if (remote.entity.kind != mp::EntityKind::player || !remote.handle) continue;
            const auto player = remote.entity.player.id;
            attach(player, remote.handle);
            known_players_.insert(player);
        }
    }

    void poll_input()
    {
        if (pending_request_ && Clock::now() >= request_deadline_) {
            pending_request_ = 0;
            game_.seat_denied(game_.context);
        }
        if (!pending_request_) {
            gta6_seat_input input{};
            if (game_.poll_seat_input(game_.context, &input)) {
                const auto target = std::find_if(remotes_.begin(), remotes_.end(), [&](const auto& pair) {
                    return pair.second.handle && pair.second.handle == input.vehicle && vehicles_.count(pair.first);
                });
                if (target != remotes_.end() && input.seat < vehicles_.at(target->first).seat_count &&
                    input.enter <= 1 && session_.send_packet(seat_request,
                        SeatRequest{target->first, next_request_, input.seat, input.enter})) {
                    pending_request_ = next_request_++;
                    if (!next_request_) ++next_request_;
                    request_deadline_ = Clock::now() + 5s;
                } else {
                    game_.seat_denied(game_.context);
                }
            }
        }
        if (!game_.poll_chat) return;
        char text[mp::max_chat_bytes];
        const auto count = game_.poll_chat(game_.context, text, sizeof(text));
        if (count && count <= sizeof(text)) session_.send_chat({text, count});
    }

    void publish_state()
    {
        const auto now = Clock::now();
        if (now < next_publish_) return;
        next_publish_ = now + 100ms;
        mp_adapter_state state{};
        if (game_.read_state(game_.context, local_, &state) == GTA6_GAME_READY)
            session_.send_local_state(state_for_network(state));
        const auto placed = placed_.find(session_.player());
        if (placed == placed_.end() || placed->second.seat != 0) return;
        const auto& placement = placed->second;
        const auto snapshot = occupancy_.find(placement.entity);
        if (snapshot == occupancy_.end()) return;
        const auto& seats = snapshot->second;
        if (seats.occupants[0] != session_.player() ||
            game_.read_state(game_.context, placement.vehicle, &state) != GTA6_GAME_READY) return;
        if (driver_entity_ != placement.entity || driver_generation_ != seats.driver_generation) {
            driver_entity_ = placement.entity;
            driver_generation_ = seats.driver_generation;
            sequence_ = 0;
        }
        session_.send_packet(driver_state, DriverState{placement.entity, driver_generation_,
            ++sequence_, state_for_network(state)});
    }

    void remove(const Remote& remote)
    {
        if (remote.entity.kind == mp::EntityKind::object && remote.handle && remote.authority.value_or(false))
            game_.set_vehicle_authority(game_.context, remote.handle, 0);
        if (remote.entity.kind == mp::EntityKind::player) {
            placed_.erase(remote.entity.player.id);
            known_players_.erase(remote.entity.player.id);
            animate_seats_.erase(remote.entity.player.id);
        }
        game_.remove_remote(game_.context, remote.entity.id, remote.handle);
    }

    void clear_world()
    {
        const auto local = placed_.find(local_player_id_);
        if (local_ && local != placed_.end()) game_.set_seat(game_.context, local_, 0, 0, 0);
        if (pending_request_) {
            pending_request_ = 0;
            game_.seat_denied(game_.context);
        }
        for (const auto& [id, remote] : remotes_) remove(remote);
        remotes_.clear();
        vehicles_.clear();
        occupancy_.clear();
        placed_.clear();
        known_players_.clear();
        animate_seats_.clear();
    }

    gta6_game_v1 game_;
    std::string address_;
    std::uint16_t port_;
    std::string nickname_;
    bool preparing_{};
    bool connecting_{};
    bool failed_{};
    bool ready_sent_{};
    bool acknowledged_{};
    gta6_handle local_{};
    std::optional<mp_adapter_state> local_reset_;
    mp::PlayerId local_player_id_{};
    std::uint32_t next_request_{1};
    std::uint32_t pending_request_{};
    mp::EntityId driver_entity_{};
    std::uint32_t driver_generation_{};
    std::uint32_t sequence_{};
    Clock::time_point next_publish_{};
    Clock::time_point ready_deadline_{};
    Clock::time_point request_deadline_{};
    std::map<mp::EntityId, Remote> remotes_;
    std::map<mp::EntityId, Vehicle> vehicles_;
    std::map<mp::EntityId, Seats> occupancy_;
    std::map<mp::PlayerId, Placement> placed_;
    std::set<mp::PlayerId> known_players_;
    std::set<mp::PlayerId> animate_seats_;
    mp::ClientSession session_;
};

mp_result MP_CALL start(const gta6_game_v1* game, const gta6_client_options* options, void** instance)
{
    if (!instance) return MP_INVALID_ARGUMENT;
    *instance = nullptr;
    if (!game || game->size < sizeof(*game) || !options || !options->address || !options->port ||
        !options->nickname || !options->cache_path || !*options->cache_path ||
        !game->prepare_world || !game->suppress_population || !game->local_player ||
        !game->spawn_player || !game->spawn_vehicle || !game->remove_remote || !game->read_state ||
        !game->apply_state || !game->set_seat || !game->set_vehicle_authority ||
        !game->poll_seat_input || !game->seat_denied || !game->release_world) return MP_INVALID_ARGUMENT;
    try {
        *instance = new Client(*game, *options);
        return MP_OK;
    } catch (...) {
        return MP_RUNTIME_ERROR;
    }
}

int MP_CALL tick(void* instance)
{
    try {
        return instance ? static_cast<Client*>(instance)->tick() : GTA6_GAME_FAILED;
    } catch (...) {
        return GTA6_GAME_FAILED;
    }
}

void MP_CALL stop(void* instance) { delete static_cast<Client*>(instance); }

const gta6_client_v1 client_api{sizeof(gta6_client_v1), start, tick, stop};

std::mutex launch_mutex;
std::optional<mp::AdapterLaunch> launch;
Client* launched_client{};

}

extern "C" MP_ADAPTER_EXPORT mp_result MP_CALL
gta6_client_query(std::uint32_t version, const gta6_client_v1** result)
{
    if (!result || version != GTA6_CLIENT_ABI_V1) return MP_INVALID_ARGUMENT;
    *result = &client_api;
    return MP_OK;
}

extern "C" MP_ADAPTER_EXPORT DWORD WINAPI OrvexInitialize(void* parameter) noexcept
{
    if (!parameter || *static_cast<const DWORD*>(parameter) != 1) return MP_INVALID_ARGUMENT;
    try {
        int argc{};
        auto* argv = CommandLineToArgvW(GetCommandLineW(), &argc);
        if (!argv) return MP_INVALID_ARGUMENT;
        const std::unique_ptr<wchar_t*, decltype(&LocalFree)> arguments(argv, LocalFree);
        auto options = mp::parse_adapter_launch(argc, arguments.get());
        if (!options) return MP_INVALID_ARGUMENT;
        std::lock_guard<std::mutex> lock(launch_mutex);
        if (launch) return MP_BUSY;
        const auto hook_result = gta6::c_hook_story::hook();
        if (hook_result != MP_OK) return hook_result;
        launch = std::move(options);
        return MP_OK;
    } catch (...) {
        return MP_RUNTIME_ERROR;
    }
}

/* Called by the Scarlett profile on its guest game thread after it installs
 * and validates the native callbacks. The bridge owns those callbacks. */
extern "C" MP_ADAPTER_EXPORT int MP_CALL
gta6_launcher_tick(const gta6_game_v1* game, const wchar_t* cache, const wchar_t* log)
{
    try {
        if (!launched_client) {
            std::lock_guard<std::mutex> lock(launch_mutex);
            if (!launch) return GTA6_GAME_PENDING;
            const gta6_client_options options{launch->address.c_str(), launch->port,
                launch->nickname.c_str(), cache, log};
            void* instance{};
            if (start(game, &options, &instance) != MP_OK) return GTA6_GAME_FAILED;
            launched_client = static_cast<Client*>(instance);
        }
        const auto result = tick(launched_client);
        if (result == GTA6_GAME_READY && !launch->ready_event.empty()) {
            if (!launch->signal_ready()) return GTA6_GAME_FAILED;
            launch->ready_event.clear();
        }
        return result;
    } catch (...) {
        return GTA6_GAME_FAILED;
    }
}

extern "C" MP_ADAPTER_EXPORT void MP_CALL gta6_launcher_stop()
{
    stop(std::exchange(launched_client, nullptr));
    std::lock_guard<std::mutex> lock(launch_mutex);
    if (gta6::c_hook_story::shutdown() != MP_OK) mp_log("GTA VI Scarlett: story hook shutdown failed");
    launch.reset();
}
