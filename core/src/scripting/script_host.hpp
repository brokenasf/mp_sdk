#pragma once

#include "protocol/messages/resource_values.hpp"

#include <mp/shared/types/entity.hpp>
#include <mp/shared/types/script_api.hpp>

#include <chrono>
#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace mp::script {

inline constexpr unsigned api_version = mp::script_api_version;
inline constexpr std::size_t max_remote_arguments = wire::resource_event_arguments;
inline constexpr std::size_t max_remote_string_bytes = wire::resource_event_string_bytes;
inline constexpr std::size_t max_name_bytes = wire::resource_event_name_bytes;

using Clock = std::chrono::steady_clock;
using Value = wire::ScriptValue;
using Values = wire::ScriptValues;

struct ScriptSource {
    std::string name;
    std::string text;
};

struct AdapterFunction {
    std::string name; // adapterId.functionName
    std::string permission;
    std::function<bool(const Values&, Values&, std::string&)> invoke;
};

// Services run synchronously on the host's owner thread. Mutations and queries
// go through the owning session instead of granting access to runtime pointers.
struct Services {
    std::function<std::optional<Entity>(EntityId)> entity;
    std::function<EntityId(PlayerId)> player_entity;
    std::function<std::vector<Entity>(std::optional<WorldId>)> list_entities;
    std::function<PlayerId()> local_player;
    std::function<bool(PlayerId, WorldId, const EntityState&)> teleport;
    std::function<EntityId(WorldId, const EntityState&)> create_object;
    std::function<bool(EntityId, const EntityState&)> update_object;
    std::function<bool(EntityId)> destroy_object;
    std::function<bool(PlayerId, std::string_view)> message;
    std::function<bool(std::string_view resource, std::string_view event, PlayerId, const Values&)> emit_remote;
    std::function<std::optional<std::string_view>(std::string_view resource, std::string_view path)> read_file;
    std::function<bool(std::string_view)> capability;
    std::function<void(std::string_view)> log;
    std::function<void(std::string_view resource, std::string_view operation)> trace;
    std::vector<AdapterFunction> adapter_functions;
};

enum class CommandResult { not_found, denied, failed, ok };
enum class RemoteResult { not_found, queued, overflow };
using EventFence = std::uint64_t;

class ScriptHost {
public:
    explicit ScriptHost(bool server, Services services = {});
    ~ScriptHost();
    ScriptHost(const ScriptHost&) = delete;
    ScriptHost& operator=(const ScriptHost&) = delete;

    bool start(std::string_view resource, const std::vector<ScriptSource>& sources,
               const std::vector<std::string>& permissions);
    void stop(std::string_view resource);
    void stop_all();
    void tick(Clock::time_point now = Clock::now());

    // An event copies the snapshot. An entity handle only resolves while its ID
    // is live. Mutations made by scripts can enqueue events without reentry.
    void emit(std::string_view event, const Entity* snapshot = nullptr);
    void flush_events();
    EventFence event_fence() const noexcept;
    bool events_pending(EventFence fence) const noexcept;
    RemoteResult remote(std::string_view resource, std::string_view event, PlayerId sender, Values values);
    CommandResult command(std::string_view line, PlayerId player = 0);
    void key(std::string_view key_name);
    bool running(std::string_view resource) const;
    std::optional<std::string_view> failure() const noexcept;

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

}
