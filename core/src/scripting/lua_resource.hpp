#pragma once

#include "scripting/script_host.hpp"

#include <mp/shared/types/limits.hpp>
#include <mp/adapter/server_adapter.h>

// User scripts can call bindings with arbitrary argument types in Release too.
#ifndef SOL_ALL_SAFETIES_ON
#  define SOL_ALL_SAFETIES_ON 1
#endif
#include <sol/sol.hpp>

#include <array>
#include <deque>
#include <map>
#include <set>

namespace mp::script {

inline constexpr std::size_t max_registrations = 256;
inline constexpr std::size_t max_adapter_values = MP_LUA_MAX_VALUES;
inline constexpr std::size_t max_command_arguments = 16;
inline constexpr std::size_t max_adapter_string_bytes = MP_LUA_MAX_STRING_BYTES;

using Token = std::uint32_t;
enum class HandlerKind { event, remote, key, timer };

struct Event {
    EventFence sequence;
    std::string name;
    std::optional<Entity> snapshot;
    HandlerKind kind{};
    PlayerId sender{};
    EntityId sender_entity{};
    Values arguments;
};

struct PendingEvent {
    std::shared_ptr<const Event> event;
    Token next = 1;
    Token last{};
};

struct Handler {
    HandlerKind kind{};
    std::string name;
    sol::protected_function function;
    Clock::time_point due{};
    std::chrono::milliseconds interval{};
};

enum class CommandSource { player, console, both };

struct Command {
    CommandSource source{};
    sol::protected_function function;
};

struct LuaMemory {
    std::size_t used{};
    bool exhausted{};
};

struct LuaCloser {
    void operator()(lua_State* state) const noexcept { lua_close(state); }
};

struct LuaResource {
    LuaResource(bool server, const Services&, std::string name, const std::vector<std::string>& permissions);

    bool has_permission(std::string_view permission) const;
    Token add(Handler handler);

    bool server;
    const Services& services;
    std::string name;
    std::set<std::string, std::less<>> permissions;
    LuaMemory memory;
    std::unique_ptr<lua_State, LuaCloser> state;
    std::map<Token, Handler> handlers;
    std::map<std::string, Command, std::less<>> commands;
    std::deque<PendingEvent> events;
    std::set<EntityId> owned_objects;
    std::function<bool(std::string_view)> command_registered;
    Token next_token = 1;
    Clock::time_point now = Clock::now();
    unsigned instructions_this_call{};
    unsigned instructions_this_tick{};
    unsigned calls_this_tick{};
    bool failed{};
    bool stopping{};
};

struct PlayerHandle {
    const LuaResource* resource{};
    PlayerId id{};
    EntityId entity_id{};
    std::array<char, max_nickname_bytes> nickname{};
    std::size_t nickname_size{};
};

struct EntityHandle {
    const LuaResource* resource{};
    EntityId id{};
    EntityKind kind{};
};

void bind_lua_api(LuaResource& resource);
PlayerHandle player_handle(const LuaResource& resource, const Entity& entity);
EntityHandle entity_handle(const LuaResource& resource, const Entity& entity);
std::optional<PlayerHandle> find_player(const LuaResource&, PlayerId);
void push_value(lua_State* state, const Value& value);

}
