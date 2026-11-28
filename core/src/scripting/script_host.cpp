#include "scripting/lua_resource.hpp"

#include <mp/shared/types/limits.hpp>

#include <algorithm>
#include <cstdlib>
#include <cstring>
#include <utility>

namespace mp::script {
namespace {

constexpr std::size_t memory_limit = 4 * 1024 * 1024;
constexpr unsigned hook_interval = 1000;
constexpr unsigned instructions_per_call = 100000;
constexpr unsigned instructions_per_tick = 400000;
constexpr unsigned calls_per_tick = 128;
constexpr std::size_t max_pending_events = 2048;
constexpr std::size_t max_diagnostic_bytes = 512;

void* allocate_lua(void* opaque, void* pointer, std::size_t old_size, std::size_t new_size)
{
    auto& memory = *static_cast<LuaMemory*>(opaque);
    if (!pointer) old_size = 0;
    if (!new_size) {
        std::free(pointer);
        memory.used -= old_size;
        return nullptr;
    }
    const auto remaining = memory.used - old_size;
    if (new_size > memory_limit - remaining) {
        memory.exhausted = true;
        return nullptr;
    }
    auto* allocation = std::realloc(pointer, new_size);
    if (allocation) memory.used = remaining + new_size;
    else memory.exhausted = true;
    return allocation;
}

LuaResource& resource_of(lua_State* state)
{
    static_assert(LUA_EXTRASPACE >= sizeof(LuaResource*));
    LuaResource* resource{};
    std::memcpy(&resource, lua_getextraspace(state), sizeof(resource));
    return *resource;
}

void instruction_hook(lua_State* state, lua_Debug*)
{
    auto& resource = resource_of(state);
    resource.instructions_this_call += hook_interval;
    resource.instructions_this_tick += hook_interval;
    if (resource.instructions_this_call >= instructions_per_call) {
        resource.failed = true;
        luaL_error(state, "Lua callback instruction budget exhausted");
    }
    if (resource.instructions_this_tick >= instructions_per_tick)
        luaL_error(state, "Lua resource instruction budget for this tick exhausted");
}

void log_error(LuaResource& resource, std::string_view operation, std::string_view message)
{
    if (!resource.services.log) return;
    auto diagnostic = resource.name;
    diagnostic.append(": ").append(operation).append(": ");
    diagnostic.append(message.substr(0, max_diagnostic_bytes));
    resource.services.log(diagnostic);
}

std::string_view error_message(lua_State* state, std::string_view fallback)
{
    // Converting a Lua number would allocate outside the protected call.
    if (lua_type(state, -1) != LUA_TSTRING) return fallback;
    std::size_t size{};
    const auto* message = lua_tolstring(state, -1, &size);
    return {message, size};
}

bool call(LuaResource& resource, int arguments, std::string_view operation)
{
    if (resource.services.trace) resource.services.trace(resource.name, operation);
    auto* state = resource.state.get();
    resource.instructions_this_call = 0;
    ++resource.calls_this_tick;
    lua_sethook(state, &instruction_hook, LUA_MASKCOUNT, hook_interval);
    const auto result = lua_pcall(state, arguments, 0, 0);
    lua_sethook(state, nullptr, 0, 0);
    if (resource.memory.exhausted) resource.failed = true;
    if (result == LUA_OK && !resource.failed) return true;
    if (result == LUA_OK) {
        log_error(resource, operation, "Lua resource memory limit exhausted");
    } else {
        log_error(resource, operation, error_message(state, "Lua error"));
        lua_pop(state, 1);
    }
    return false;
}

struct Invocation {
    const sol::protected_function* function{};
    const PlayerHandle* player{};
    const EntityHandle* entity{};
    const Values* values{};
    bool pass_player{};
};

int invoke_lua(lua_State* state)
{
    const auto& invocation = *static_cast<const Invocation*>(lua_touserdata(state, 1));
    invocation.function->push(state);
    int count = 0;
    if (invocation.pass_player) {
        if (invocation.player) sol::stack::push(state, *invocation.player);
        else lua_pushnil(state);
        ++count;
    }
    if (invocation.entity) {
        sol::stack::push(state, *invocation.entity);
        ++count;
    }
    if (invocation.values) {
        for (const auto& value : *invocation.values) {
            push_value(state, value);
            ++count;
        }
    }
    lua_call(state, count, 0);
    return 0;
}

bool available(const LuaResource& resource)
{
    return !resource.failed && !resource.stopping && resource.calls_this_tick < calls_per_tick &&
           resource.instructions_this_tick <= instructions_per_tick - instructions_per_call;
}

bool invoke(LuaResource& resource, const Invocation& invocation, std::string_view operation)
{
    if (!available(resource)) return false;
    auto* state = resource.state.get();
    if (!lua_checkstack(state, static_cast<int>(max_adapter_values) + 4)) {
        resource.failed = true;
        log_error(resource, operation, "Unable to reserve Lua callback stack");
        return false;
    }
    lua_pushcfunction(state, &invoke_lua);
    lua_pushlightuserdata(state, const_cast<Invocation*>(&invocation));
    return call(resource, 1, operation);
}

void require_library(lua_State* state, const char* name, lua_CFunction open)
{
    luaL_requiref(state, name, open, 1);
    lua_pop(state, 1);
}

int initialize_lua(lua_State* state)
{
    require_library(state, "_G", luaopen_base);
    require_library(state, LUA_TABLIBNAME, luaopen_table);
    require_library(state, LUA_STRLIBNAME, luaopen_string);
    require_library(state, LUA_MATHLIBNAME, luaopen_math);
    require_library(state, LUA_UTF8LIBNAME, luaopen_utf8);

    // Keep native loading, process and file APIs outside the resource VM.
    // Also prevent scripts from intercepting quota errors or creating threads.
    for (const char* key : {"ffi", "require", "package", "io", "os", "debug", "coroutine",
                            "collectgarbage", "dofile", "load", "loadfile", "getmetatable",
                            "setmetatable", "pcall", "xpcall", "print", "warn"}) {
        lua_pushnil(state);
        lua_setglobal(state, key);
    }
    lua_getglobal(state, LUA_STRLIBNAME);
    // Pattern operations do substantial work in C, outside the instruction hook.
    for (const char* key : {"dump", "find", "gmatch", "gsub", "match"}) {
        lua_pushnil(state);
        lua_setfield(state, -2, key);
    }
    lua_pop(state, 1);

    // table.move can traverse a huge sparse range without allocating or running Lua instructions.
    lua_getglobal(state, LUA_TABLIBNAME);
    lua_pushnil(state);
    lua_setfield(state, -2, "move");
    lua_pop(state, 1);

    bool bound = false;
    try {
        bind_lua_api(resource_of(state));
        bound = true;
    } catch (...) {
        // Raise the Lua error after leaving the C++ catch.
    }
    if (!bound) return luaL_error(state, "Unable to register Lua SDK API");
    return 0;
}

bool subscribed(const LuaResource& resource, HandlerKind kind, std::string_view name)
{
    return std::any_of(resource.handlers.begin(), resource.handlers.end(),
        [&](const auto& entry) { return entry.second.kind == kind && entry.second.name == name; });
}

bool player_event(std::string_view name)
{
    return name == "playerJoin" || name == "playerQuit" || name == "playerReady" || name == "death";
}

bool deliver_event(LuaResource& resource, PendingEvent& pending)
{
    const auto& event = *pending.event;
    if (!available(resource)) return false;
    const bool remote = event.kind == HandlerKind::remote;
    const auto player = remote && resource.server
        ? find_player(resource, event.sender)
        : event.snapshot && player_event(event.name)
        ? std::optional<PlayerHandle>(player_handle(resource, *event.snapshot))
        : event.kind == HandlerKind::key && resource.services.local_player
            ? find_player(resource, resource.services.local_player())
            : std::nullopt;
    if (remote && resource.server && (!player || player->entity_id != event.sender_entity)) return true;
    const auto entity = event.snapshot && !player_event(event.name)
        ? std::optional<EntityHandle>(entity_handle(resource, *event.snapshot))
        : std::nullopt;
    while (available(resource)) {
        const auto found = resource.handlers.lower_bound(pending.next);
        if (found == resource.handlers.end() || found->first > pending.last) return true;
        const auto token = found->first;
        pending.next = token + 1;
        if (found->second.kind == event.kind && found->second.name == event.name) {
            invoke(resource,
                   {&found->second.function, player ? &*player : nullptr, entity ? &*entity : nullptr,
                    remote ? &event.arguments : nullptr,
                    remote ? resource.server : event.kind == HandlerKind::key || player_event(event.name)},
                   event.name);
        }
        if (token == pending.last) return true;
    }
    return false;
}

}

LuaResource::LuaResource(bool server_side, const Services& host_services, std::string resource_name,
                         const std::vector<std::string>& grants)
    : server(server_side), services(host_services), name(std::move(resource_name)),
      permissions(grants.begin(), grants.end()), state(lua_newstate(&allocate_lua, &memory))
{
    if (state) {
        auto* self = this;
        std::memcpy(lua_getextraspace(state.get()), &self, sizeof(self));
    }
}

bool LuaResource::has_permission(std::string_view permission) const
{
    return !permission.empty() && permissions.find(permission) != permissions.end();
}

Token LuaResource::add(Handler handler)
{
    if (!next_token || handlers.size() + commands.size() >= max_registrations)
        throw sol::error("Lua registration limit reached");
    const auto token = next_token++;
    handlers.emplace(token, std::move(handler));
    return token;
}

struct ScriptHost::Impl {
    bool server;
    Services services;
    std::vector<std::unique_ptr<LuaResource>> resources;
    EventFence last_event{};

    Impl(bool server_side, Services host_services)
        : server(server_side), services(std::move(host_services)) {}

    static bool has_space(LuaResource& resource, std::string_view name)
    {
        if (resource.events.size() < max_pending_events) return true;
        resource.failed = true;
        log_error(resource, name, "Lua resource event queue exhausted");
        return false;
    }

    void enqueue(HandlerKind kind, std::string_view name, const Entity* snapshot = nullptr)
    {
        if (!wire::valid_script_name(name)) return;
        std::shared_ptr<const Event> event;
        for (auto& resource : resources) {
            if (resource->failed || resource->stopping) continue;
            if (!subscribed(*resource, kind, name) || !has_space(*resource, name)) continue;
            if (!event) {
                event = std::make_shared<Event>(Event{++last_event, std::string(name),
                    snapshot ? std::optional<Entity>(*snapshot) : std::nullopt, kind, 0, 0, {}});
            }
            resource->events.push_back({event, 1, resource->next_token - 1});
        }
    }

    auto find(std::string_view resource)
    {
        return std::find_if(resources.begin(), resources.end(), [&](const auto& value) {
            return value->name == resource;
        });
    }

    LuaResource* command_owner(std::string_view name) const
    {
        for (const auto& resource : resources) {
            if (!resource->failed && resource->commands.find(name) != resource->commands.end())
                return resource.get();
        }
        return nullptr;
    }

    void stop_resource(LuaResource& resource) const
    {
        resource.stopping = true;
        if (services.destroy_object) {
            for (const auto id : resource.owned_objects) services.destroy_object(id);
        }
        resource.owned_objects.clear();
    }

};

ScriptHost::ScriptHost(bool server, Services services)
    : impl_(std::make_unique<Impl>(server, std::move(services))) {}

ScriptHost::~ScriptHost() { stop_all(); }

bool ScriptHost::start(std::string_view name, const std::vector<ScriptSource>& sources,
                       const std::vector<std::string>& permissions)
{
    if (!wire::valid_script_name(name) || running(name)) return false;
    auto resource = std::make_unique<LuaResource>(impl_->server, impl_->services, std::string(name), permissions);
    auto* state = resource->state.get();
    if (!state) {
        log_error(*resource, "initialize", "Unable to allocate Lua state");
        return false;
    }
    resource->command_registered = [host = impl_.get()](std::string_view command) {
        return host->command_owner(command) != nullptr;
    };
    // Reserve before executing scripts, so moving a successful resource into
    // the host cannot fail after it has created world objects.
    impl_->resources.reserve(impl_->resources.size() + 1);
    const auto load = [&] {
        lua_pushcfunction(state, &initialize_lua);
        if (!call(*resource, 0, "initialize")) return false;
        for (const auto& source : sources) {
            if (!available(*resource)) {
                log_error(*resource, source.name, "Lua resource startup budget exhausted");
                return false;
            }
            const auto source_name = "@" + source.name;
            if (luaL_loadbufferx(state, source.text.data(), source.text.size(), source_name.c_str(), "t") != LUA_OK) {
                log_error(*resource, source.name, error_message(state, "Unable to load Lua text"));
                return false;
            }
            if (!call(*resource, 0, source.name)) return false;
        }
        return true;
    };
    bool loaded;
    try {
        loaded = load();
    } catch (...) {
        impl_->stop_resource(*resource);
        throw;
    }
    if (!loaded) {
        impl_->stop_resource(*resource);
        return false;
    }
    impl_->resources.push_back(std::move(resource));
    return true;
}

void ScriptHost::stop(std::string_view name)
{
    const auto found = impl_->find(name);
    if (found == impl_->resources.end()) return;
    impl_->stop_resource(**found);
    impl_->resources.erase(found);
}

void ScriptHost::stop_all()
{
    while (!impl_->resources.empty()) {
        impl_->stop_resource(*impl_->resources.back());
        impl_->resources.pop_back();
    }
}

void ScriptHost::emit(std::string_view event, const Entity* snapshot)
{
    impl_->enqueue(HandlerKind::event, event, snapshot);
}

void ScriptHost::flush_events()
{
    if (failure()) return;
    for (auto& resource : impl_->resources) {
        // Mutations can enqueue more events during a callback. Those events
        // stay queued until the next dispatch instead of recursively running.
        auto remaining = resource->events.size();
        while (remaining-- && deliver_event(*resource, resource->events.front())) {
            resource->events.pop_front();
        }
        if (failure()) return;
    }
}

EventFence ScriptHost::event_fence() const noexcept { return impl_->last_event; }

bool ScriptHost::events_pending(EventFence fence) const noexcept
{
    return std::any_of(impl_->resources.begin(), impl_->resources.end(), [fence](const auto& resource) {
        return !resource->events.empty() && resource->events.front().event->sequence <= fence;
    });
}

void ScriptHost::tick(Clock::time_point now)
{
    for (auto& resource : impl_->resources) {
        resource->instructions_this_tick = 0;
        resource->calls_this_tick = 0;
        resource->now = now;
    }
    flush_events();
    if (failure()) return;
    for (auto& resource : impl_->resources) {
        std::vector<Token> due;
        for (const auto& [token, handler] : resource->handlers) {
            if (handler.kind == HandlerKind::timer && now >= handler.due) due.push_back(token);
        }
        for (auto token : due) {
            if (!available(*resource)) break;
            const auto found = resource->handlers.find(token);
            if (found == resource->handlers.end()) continue;
            auto& handler = found->second;
            const auto repeat = handler.interval > std::chrono::milliseconds::zero();
            if (repeat) handler.due = now + handler.interval;
            invoke(*resource, {&handler.function}, "timer");
            if (!repeat) resource->handlers.erase(token);
            if (failure()) return;
        }
    }
}

RemoteResult ScriptHost::remote(std::string_view name, std::string_view event, PlayerId sender, Values values)
{
    if (!wire::valid_script_name(event) || values.size() > max_remote_arguments || failure())
        return RemoteResult::not_found;
    const auto found = impl_->find(name);
    if (found == impl_->resources.end()) return RemoteResult::not_found;
    auto& resource = **found;
    if (resource.stopping || !subscribed(resource, HandlerKind::remote, event)) return RemoteResult::not_found;
    const auto player = resource.server ? find_player(resource, sender) : std::nullopt;
    if (resource.server && !player) return RemoteResult::not_found;
    if (!Impl::has_space(resource, event)) return RemoteResult::overflow;
    auto pending = std::make_shared<Event>(Event{++impl_->last_event, std::string(event), {},
        HandlerKind::remote, sender, player ? player->entity_id : EntityId{}, std::move(values)});
    resource.events.push_back({std::move(pending), 1, resource.next_token - 1});
    return RemoteResult::queued;
}

CommandResult ScriptHost::command(std::string_view line, PlayerId player)
{
    constexpr std::string_view spaces = " \t\r\n";
    if (!impl_->server || line.size() > max_chat_bytes || failure()) return CommandResult::denied;
    const auto begin = line.find_first_not_of(spaces);
    if (begin == std::string_view::npos) return CommandResult::not_found;
    line.remove_prefix(begin);
    if (line.front() == '/') line.remove_prefix(1);
    const auto end = line.find_first_of(spaces);
    const auto name = line.substr(0, end);
    auto* resource = impl_->command_owner(name);
    if (!resource) return CommandResult::not_found;
    const auto& command = resource->commands.find(name)->second;
    if ((player && command.source == CommandSource::console) ||
        (!player && command.source == CommandSource::player)) return CommandResult::denied;
    const auto source = find_player(*resource, player);
    if (player && !source) return CommandResult::denied;
    Values values;
    auto next = end;
    while (next != std::string_view::npos) {
        next = line.find_first_not_of(spaces, next);
        if (next == std::string_view::npos) break;
        const auto tail = line.find_first_of(spaces, next);
        if (values.size() == max_command_arguments) return CommandResult::denied;
        values.emplace_back(std::string(line.substr(next, tail - next)));
        next = tail;
    }
    const bool success = invoke(*resource, {&command.function, source ? &*source : nullptr, nullptr, &values, true},
                                name);
    return success ? CommandResult::ok : CommandResult::failed;
}

void ScriptHost::key(std::string_view key_name)
{
    if (!impl_->server) impl_->enqueue(HandlerKind::key, key_name);
}

bool ScriptHost::running(std::string_view name) const
{
    return impl_->find(name) != impl_->resources.end();
}

std::optional<std::string_view> ScriptHost::failure() const noexcept
{
    for (const auto& resource : impl_->resources) {
        if (resource->failed) return resource->name;
    }
    return std::nullopt;
}

}
