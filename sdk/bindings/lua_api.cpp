#include "scripting/lua_resource.hpp"

#include "protocol/utf8.hpp"
#include "protocol/validation.hpp"

#include <algorithm>
#include <cmath>
#include <limits>
#include <tuple>
#include <type_traits>
#include <utility>

namespace mp::script {
namespace {

constexpr auto max_timer_delay = std::chrono::hours{24};
constexpr std::size_t max_log_bytes = 512;

[[noreturn]] void invalid(const char* message)
{
    throw sol::error(message);
}

void require_name(std::string_view name)
{
    if (!wire::valid_script_name(name)) invalid("Invalid Lua SDK name");
}

std::uint32_t sdk_id(std::int64_t id)
{
    if (id < 0 || id > std::numeric_limits<std::uint32_t>::max()) invalid("ID outside SDK range");
    return static_cast<std::uint32_t>(id);
}

float component(double value)
{
    if (!std::isfinite(value) || std::abs(value) > std::numeric_limits<float>::max())
        invalid("Transform components must be finite floats");
    return static_cast<float>(value);
}

std::optional<Entity> resolve(const EntityHandle& handle)
{
    const auto& service = handle.resource->services.entity;
    return service ? service(handle.id) : std::nullopt;
}

std::optional<Entity> resolve(const PlayerHandle& player)
{
    const auto& services = player.resource->services;
    if (!player.id || !services.player_entity || services.player_entity(player.id) != player.entity_id ||
        !services.entity) return std::nullopt;
    auto entity = services.entity(player.entity_id);
    if (!entity || entity->kind != EntityKind::player || entity->player.id != player.id) return std::nullopt;
    return entity;
}

template<class Handle>
Entity live(const Handle& handle)
{
    auto entity = resolve(handle);
    if (!entity) invalid("Stale player or entity handle");
    return std::move(*entity);
}

bool store_transform(const LuaResource& resource, const Entity& entity, const EntityState& state)
{
    const auto& services = resource.services;
    if (!wire::valid_state(state, std::numeric_limits<float>::max()))
        invalid("Invalid transform, expected a unit quaternion");
    if (entity.kind == EntityKind::player)
        return services.teleport && services.teleport(entity.player.id, entity.world, state);
    if (resource.owned_objects.find(entity.id) == resource.owned_objects.end()) return false;
    return services.update_object && services.update_object(entity.id, state);
}

template<std::size_t Size>
sol::table make_vector(sol::state_view lua, const std::array<float, Size>& vector)
{
    auto out = lua.create_table(static_cast<int>(Size), 0);
    for (std::size_t i = 0; i < Size; ++i) out[i + 1] = vector[i];
    return out;
}

template<std::size_t Size>
std::array<float, Size> vector_field(const sol::object& object)
{
    if (object.get_type() != sol::type::table) invalid("Expected a transform vector table");
    const auto table = object.as<sol::table>();
    std::array<float, Size> result{};
    for (std::size_t i = 0; i < Size; ++i) {
        auto value = table.raw_get<sol::object>(i + 1);
        if (value.get_type() != sol::type::number) invalid("Expected a numeric transform vector");
        result[i] = component(value.as<double>());
    }
    return result;
}

EntityState transform_field(const sol::table& table, EntityState state)
{
    const auto position = table.raw_get<sol::object>("position");
    const auto rotation = table.raw_get<sol::object>("rotation");
    const auto velocity = table.raw_get<sol::object>("velocity");
    const auto animation = table.raw_get<sol::object>("animation");
    if (position.valid()) state.position = vector_field<3>(position);
    if (rotation.valid()) state.rotation = vector_field<4>(rotation);
    if (velocity.valid()) state.velocity = vector_field<3>(velocity);
    if (animation.valid()) {
        if (!animation.is<std::int64_t>()) invalid("Expected an integer animation ID");
        state.animation = sdk_id(animation.as<std::int64_t>());
    }
    if (!wire::valid_state(state, std::numeric_limits<float>::max()))
        invalid("Invalid transform, expected a unit quaternion");
    return state;
}

template<class Handle>
void bind_transform(sol::usertype<Handle>& type, bool server)
{
    type["exists"] = [](const Handle& handle) { return resolve(handle).has_value(); };
    type["getId"] = [](const Handle& handle) { return handle.id; };
    type["id"] = sol::readonly(&Handle::id);
    type["getWorld"] = [](const Handle& handle) { return live(handle).world; };
    type["getPosition"] = [](const Handle& handle) {
        const auto value = live(handle).state.position;
        return std::make_tuple(value[0], value[1], value[2]);
    };
    type["getRotation"] = [](const Handle& handle) {
        const auto value = live(handle).state.rotation;
        return std::make_tuple(value[0], value[1], value[2], value[3]);
    };
    type["getVelocity"] = [](const Handle& handle) {
        const auto value = live(handle).state.velocity;
        return std::make_tuple(value[0], value[1], value[2]);
    };
    type["getAnimation"] = [](const Handle& handle) { return live(handle).state.animation; };
    type["getTransform"] = [](const Handle& handle, sol::this_state lua_state) {
        const auto state = live(handle).state;
        sol::state_view lua(lua_state);
        auto out = lua.create_table(0, 4);
        out["position"] = make_vector(lua, state.position);
        out["rotation"] = make_vector(lua, state.rotation);
        out["velocity"] = make_vector(lua, state.velocity);
        out["animation"] = state.animation;
        return out;
    };
    if (!server) return;
    type["setPosition"] = [](const Handle& handle, double x, double y, double z) {
        auto entity = live(handle);
        entity.state.position = {component(x), component(y), component(z)};
        return store_transform(*handle.resource, entity, entity.state);
    };
    type["setRotation"] = [](const Handle& handle, double x, double y, double z, double w) {
        auto entity = live(handle);
        entity.state.rotation = {component(x), component(y), component(z), component(w)};
        return store_transform(*handle.resource, entity, entity.state);
    };
    type["setVelocity"] = [](const Handle& handle, double x, double y, double z) {
        auto entity = live(handle);
        entity.state.velocity = {component(x), component(y), component(z)};
        return store_transform(*handle.resource, entity, entity.state);
    };
    type["setAnimation"] = [](const Handle& handle, std::int64_t animation) {
        auto entity = live(handle);
        entity.state.animation = sdk_id(animation);
        return store_transform(*handle.resource, entity, entity.state);
    };
    type["setTransform"] = [](const Handle& handle, const sol::table& transform) {
        auto entity = live(handle);
        entity.state = transform_field(transform, entity.state);
        return store_transform(*handle.resource, entity, entity.state);
    };
}

struct RelocatePlayer {
    bool reset;

    bool operator()(const PlayerHandle& player, double x, double y, double z,
                    sol::optional<std::int64_t> world) const
    {
        const auto current = live(player);
        auto state = reset ? EntityState{} : current.state;
        state.position = {component(x), component(y), component(z)};
        const auto& teleport = player.resource->services.teleport;
        return teleport && teleport(player.id, world ? sdk_id(*world) : current.world, state);
    }
};

void bind_handles(sol::state_view lua, LuaResource& resource)
{
    auto player = lua.new_usertype<PlayerHandle>("MpPlayer", sol::no_constructor);
    auto entity = lua.new_usertype<EntityHandle>("MpEntity", sol::no_constructor);
    bind_transform(player, resource.server);
    bind_transform(entity, resource.server);

    player["getNickname"] = [](const PlayerHandle& handle) {
        return std::string_view(handle.nickname.data(), handle.nickname_size);
    };
    player["getEntity"] = [](const PlayerHandle& handle) {
        return entity_handle(*handle.resource, live(handle));
    };
    entity["getKind"] = [](const EntityHandle& handle) {
        return handle.kind == EntityKind::player ? "player" : "object";
    };
    entity["getPlayer"] = [](const EntityHandle& handle) -> sol::optional<PlayerHandle> {
        const auto current = live(handle);
        if (current.kind != EntityKind::player) return sol::nullopt;
        return player_handle(*handle.resource, current);
    };

    if (resource.server) {
        player["teleport"] = sol::as_function(RelocatePlayer{false});
        player["spawn"] = sol::as_function(RelocatePlayer{true});
        player["setWorld"] = [](const PlayerHandle& handle, std::int64_t world) {
            const auto current = live(handle);
            const auto& teleport = handle.resource->services.teleport;
            return teleport && teleport(handle.id, sdk_id(world), current.state);
        };
        player["sendMessage"] = [](const PlayerHandle& handle, std::string_view message) {
            live(handle);
            if (message.empty() || message.size() > max_chat_bytes || !valid_utf8(message) ||
                !wire::allowed_text(message)) return false;
            const auto& send = handle.resource->services.message;
            return send && send(handle.id, message);
        };
        entity["destroy"] = [&resource](const EntityHandle& handle) {
            live(handle);
            const auto found = resource.owned_objects.find(handle.id);
            if (found == resource.owned_objects.end() || !resource.services.destroy_object ||
                !resource.services.destroy_object(handle.id)) return false;
            resource.owned_objects.erase(found);
            return true;
        };
    }
    lua["MpPlayer"] = sol::lua_nil;
    lua["MpEntity"] = sol::lua_nil;
}

std::optional<WorldId> world_option(sol::optional<std::int64_t> world)
{
    return world ? std::optional<WorldId>(sdk_id(*world)) : std::nullopt;
}

void bind_world(sol::state_view lua, sol::table& mp, LuaResource& resource)
{
    auto players = lua.create_table();
    auto entities = lua.create_table();
    auto world = lua.create_table();
    players.set_function("get", [&resource](std::int64_t id) -> sol::optional<PlayerHandle> {
        const auto player = find_player(resource, sdk_id(id));
        return player ? sol::optional<PlayerHandle>(*player) : sol::nullopt;
    });
    players.set_function("localPlayer", [&resource]() -> sol::optional<PlayerHandle> {
        if (!resource.services.local_player) return sol::nullopt;
        const auto player = find_player(resource, resource.services.local_player());
        return player ? sol::optional<PlayerHandle>(*player) : sol::nullopt;
    });
    players.set_function("list", [&resource](sol::optional<std::int64_t> world_id, sol::this_state state) {
        auto list = sol::state_view(state).create_table();
        if (resource.services.list_entities) {
            std::size_t index = 1;
            for (const auto& entity : resource.services.list_entities(world_option(world_id))) {
                if (entity.kind == EntityKind::player) list[index++] = player_handle(resource, entity);
            }
        }
        return list;
    });
    entities.set_function("get", [&resource](std::int64_t id) -> sol::optional<EntityHandle> {
        const auto entity = resource.services.entity ? resource.services.entity(sdk_id(id)) : std::nullopt;
        return entity ? sol::optional<EntityHandle>(entity_handle(resource, *entity)) : sol::nullopt;
    });
    entities.set_function("list", [&resource](sol::optional<std::int64_t> world_id, sol::this_state state) {
        auto list = sol::state_view(state).create_table();
        if (resource.services.list_entities) {
            std::size_t index = 1;
            for (const auto& entity : resource.services.list_entities(world_option(world_id)))
                list[index++] = entity_handle(resource, entity);
        }
        return list;
    });
    if (resource.server) {
        world.set_function("createObject", [&resource](std::int64_t world_id, sol::optional<sol::table> transform)
            -> sol::optional<EntityHandle> {
            if (!resource.services.create_object || resource.owned_objects.size() >= max_objects) return sol::nullopt;
            const auto state = transform ? transform_field(*transform, EntityState{}) : EntityState{};
            const auto id = resource.services.create_object(sdk_id(world_id), state);
            if (!id) return sol::nullopt;
            try {
                resource.owned_objects.insert(id);
            } catch (...) {
                if (resource.services.destroy_object) resource.services.destroy_object(id);
                throw;
            }
            return EntityHandle{&resource, id, EntityKind::object};
        });
    }
    mp["players"] = players;
    mp["entities"] = entities;
    mp["world"] = world;
}

Value read_value(lua_State* state, int index, bool remote)
{
    switch (lua_type(state, index)) {
    case LUA_TNIL:
        if (!remote) return std::monostate{};
        break;
    case LUA_TBOOLEAN:
        return lua_toboolean(state, index) != 0;
    case LUA_TNUMBER:
        if (lua_isinteger(state, index)) return static_cast<std::int64_t>(lua_tointeger(state, index));
        if (const auto number = static_cast<double>(lua_tonumber(state, index)); std::isfinite(number))
            return number;
        break;
    case LUA_TSTRING: {
        std::size_t size{};
        const auto* data = lua_tolstring(state, index, &size);
        const std::string_view value(data, size);
        if (size <= (remote ? max_remote_string_bytes : max_adapter_string_bytes) && valid_utf8(value))
            return std::string(value);
        break;
    }
    default:
        break;
    }
    invalid("Unsupported Lua SDK argument");
}

Values read_args(const sol::variadic_args& args, bool remote)
{
    if (args.size() > (remote ? max_remote_arguments : max_adapter_values)) invalid("Too many Lua SDK arguments");
    Values values;
    values.reserve(args.size());
    for (auto i = args.stack_index(); i <= args.top(); ++i)
        values.push_back(read_value(args.lua_state(), i, remote));
    return values;
}

void bind_events(sol::state_view lua, sol::table& mp, LuaResource& resource)
{
    auto events = lua.create_table();
    auto add = [&resource](HandlerKind kind, std::string_view name, sol::protected_function callback) {
        require_name(name);
        if (!callback.valid()) invalid("Expected a Lua function");
        return resource.add({kind, std::string(name), std::move(callback)});
    };
    events.set_function("on", [add](std::string_view name, sol::protected_function callback) {
        return add(HandlerKind::event, name, std::move(callback));
    });
    events.set_function("onRemote", [add](std::string_view name, sol::protected_function callback) {
        return add(HandlerKind::remote, name, std::move(callback));
    });
    events.set_function("off", [&resource](Token token) {
        const auto found = resource.handlers.find(token);
        if (found == resource.handlers.end() ||
            (found->second.kind != HandlerKind::event && found->second.kind != HandlerKind::remote)) return false;
        resource.handlers.erase(found);
        return true;
    });
    if (resource.server) {
        events.set_function("emitClient", [&resource](const PlayerHandle& player, std::string_view name,
                                                       const sol::variadic_args& args) {
            live(player);
            require_name(name);
            return resource.services.emit_remote &&
                   resource.services.emit_remote(resource.name, name, player.id, read_args(args, true));
        });
    } else {
        events.set_function("emitServer", [&resource](std::string_view name, const sol::variadic_args& args) {
            require_name(name);
            return resource.services.emit_remote &&
                   resource.services.emit_remote(resource.name, name, 0, read_args(args, true));
        });
        auto keys = lua.create_table();
        keys.set_function("bind", [add](std::string_view name, sol::protected_function callback) {
            return add(HandlerKind::key, name, std::move(callback));
        });
        keys.set_function("unbind", [&resource](Token token) {
            const auto found = resource.handlers.find(token);
            if (found == resource.handlers.end() || found->second.kind != HandlerKind::key) return false;
            resource.handlers.erase(found);
            return true;
        });
        mp["keys"] = keys;
    }
    mp["events"] = events;
}

CommandSource command_source(std::string_view source)
{
    if (source == "player") return CommandSource::player;
    if (source == "console") return CommandSource::console;
    if (source == "both") return CommandSource::both;
    invalid("Unknown Lua command source");
}

void bind_commands_timers(sol::state_view lua, sol::table& mp, LuaResource& resource)
{
    if (resource.server) {
        auto commands = lua.create_table();
        commands.set_function("add", [&resource](std::string_view name, sol::protected_function callback,
                                                sol::optional<std::string_view> source) {
            require_name(name);
            if (!callback.valid()) invalid("Expected a Lua function");
            if (resource.handlers.size() + resource.commands.size() >= max_registrations)
                invalid("Lua registration limit reached");
            const auto mode = command_source(source.value_or("player"));
            if (resource.command_registered(name)) return false;
            return resource.commands.emplace(std::string(name), Command{mode, std::move(callback)}).second;
        });
        commands.set_function("remove", [&resource](std::string_view name) {
            const auto found = resource.commands.find(name);
            if (found == resource.commands.end()) return false;
            resource.commands.erase(found);
            return true;
        });
        mp["commands"] = commands;
    }

    auto timers = lua.create_table();
    auto add = [&resource](bool repeat, std::int64_t milliseconds, sol::protected_function callback) {
        if (!callback.valid()) invalid("Expected a Lua function");
        const auto delay = std::chrono::milliseconds{milliseconds};
        if (delay <= std::chrono::milliseconds::zero() || delay > max_timer_delay) invalid("Invalid Lua timer delay");
        return resource.add({HandlerKind::timer, {}, std::move(callback), resource.now + delay,
                             repeat ? delay : std::chrono::milliseconds::zero()});
    };
    timers.set_function("after", [add](std::int64_t delay, sol::protected_function callback) {
        return add(false, delay, std::move(callback));
    });
    timers.set_function("every", [add](std::int64_t delay, sol::protected_function callback) {
        return add(true, delay, std::move(callback));
    });
    timers.set_function("cancel", [&resource](Token token) {
        const auto found = resource.handlers.find(token);
        if (found == resource.handlers.end() || found->second.kind != HandlerKind::timer) return false;
        resource.handlers.erase(found);
        return true;
    });
    mp["timers"] = timers;
}

void check_adapter_result(const Value& value)
{
    if (const auto* number = std::get_if<double>(&value); number && !std::isfinite(*number))
        invalid("Adapter returned a non-finite number");
    if (const auto* string = std::get_if<std::string>(&value);
        string && (string->size() > max_adapter_string_bytes || !valid_utf8(*string)))
        invalid("Adapter returned an invalid string");
}

void bind_adapters(sol::state_view lua, sol::table& mp, const LuaResource& resource)
{
    auto adapters = lua.create_table();
    for (const auto& function : resource.services.adapter_functions) {
        if (!function.invoke || !resource.has_permission(function.permission)) continue;
        const auto dot = function.name.find('.');
        if (dot == std::string::npos) continue;
        const auto id = function.name.substr(0, dot);
        const auto name = function.name.substr(dot + 1);
        auto module = adapters.get<sol::optional<sol::table>>(id);
        if (!module) {
            module = lua.create_table();
            adapters[id] = *module;
        }
        module->set_function(name, [callback = &function, &resource](const sol::variadic_args& args) {
            if (resource.services.trace) resource.services.trace(resource.name, callback->permission);
            Values results;
            std::string diagnostic;
            if (!callback->invoke(read_args(args, false), results, diagnostic))
                invalid(diagnostic.empty() ? "Adapter function failed" : diagnostic.c_str());
            if (results.size() > max_adapter_values) invalid("Adapter returned too many values");
            sol::variadic_results output;
            auto* state = args.lua_state();
            for (const auto& result : results) {
                check_adapter_result(result);
                push_value(state, result);
                output.emplace_back(state, -1);
                lua_pop(state, 1);
            }
            return output;
        });
    }
    mp["adapter"] = adapters;
}

}

PlayerHandle player_handle(const LuaResource& resource, const Entity& entity)
{
    PlayerHandle handle{&resource, entity.player.id, entity.id};
    handle.nickname_size = std::min(handle.nickname.size(), entity.player.nickname.size());
    std::copy_n(entity.player.nickname.data(), handle.nickname_size, handle.nickname.data());
    return handle;
}

EntityHandle entity_handle(const LuaResource& resource, const Entity& entity)
{
    return {&resource, entity.id, entity.kind};
}

std::optional<PlayerHandle> find_player(const LuaResource& resource, PlayerId player)
{
    const auto& services = resource.services;
    if (!player || !services.player_entity || !services.entity) return std::nullopt;
    const auto id = services.player_entity(player);
    const auto entity = id ? services.entity(id) : std::nullopt;
    if (!entity || entity->kind != EntityKind::player || entity->player.id != player) return std::nullopt;
    return player_handle(resource, *entity);
}

void push_value(lua_State* state, const Value& value)
{
    std::visit([state](const auto& item) {
        using Type = std::decay_t<decltype(item)>;
        if constexpr (std::is_same_v<Type, std::monostate>) lua_pushnil(state);
        else if constexpr (std::is_same_v<Type, bool>) lua_pushboolean(state, item);
        else if constexpr (std::is_same_v<Type, std::int64_t>) lua_pushinteger(state, item);
        else if constexpr (std::is_same_v<Type, double>) lua_pushnumber(state, item);
        else lua_pushlstring(state, item.data(), item.size());
    }, value);
}

void bind_lua_api(LuaResource& resource)
{
    sol::state_view lua(resource.state.get());
    auto mp = lua.create_table();
    mp["apiVersion"] = api_version;
    mp.set_function("hasCapability", [&resource](std::string_view name) {
        return wire::valid_script_name(name) && resource.services.capability && resource.services.capability(name);
    });
    mp.set_function("log", [&resource](std::string_view message) {
        if (resource.services.log) resource.services.log(message.substr(0, max_log_bytes));
    });
    bind_handles(lua, resource);
    bind_world(lua, mp, resource);
    bind_events(lua, mp, resource);
    bind_commands_timers(lua, mp, resource);
    if (resource.server) {
        bind_adapters(lua, mp, resource);
    } else {
        auto resources = lua.create_table();
        resources.set_function("read", [&resource](std::string_view path) -> sol::optional<std::string_view> {
            if (!resource.services.read_file) return sol::nullopt;
            const auto data = resource.services.read_file(resource.name, path);
            return data ? sol::optional<std::string_view>(*data) : sol::nullopt;
        });
        mp["resources"] = resources;
    }
    lua["mp"] = mp;
}

}
