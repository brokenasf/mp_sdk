#include "server_session_impl.hpp"

#include "protocol/message_codec.hpp"
#include "protocol/messages/chat.hpp"
#include "protocol/messages/resource.hpp"
#include "protocol/messages/welcome.hpp"
#include "protocol/validation.hpp"

#include <algorithm>
#include <exception>
#include <iostream>
#include <utility>

namespace mp {

ServerSession::Impl::~Impl()
{
    stop_resources();
}

bool ServerSession::Impl::start_resources()
{
    try {
        auto prepared = resources.prepare_start();
        const auto& adapter_path = prepared.configuration.server_adapter;
        if (!adapter_path.empty() && !script_adapter.load(adapter_path, diagnostic)) return false;
        loaded_server_adapter = adapter_path;
        return validate_resource_capabilities(prepared.plan) && activate_resources(std::move(prepared.plan));
    } catch (const std::exception& error) {
        diagnostic = error.what();
        return false;
    }
}

bool ServerSession::Impl::validate_resource_capabilities(const resource::Plan& plan)
{
    for (const auto& entry : plan.resources) {
        for (const auto& capability : entry.capabilities) {
            if (!script_adapter.supports(capability)) {
                diagnostic = "Resource " + entry.name + " requires server capability " + capability;
                return false;
            }
        }
    }
    return true;
}

bool ServerSession::Impl::activate_resources(resource::Plan plan)
{
    script::Services services;
    services.entity = [this](EntityId id) -> std::optional<Entity> {
        const auto* entry = entities.find(id);
        if (!entry) return std::nullopt;
        return describe(id, *entry);
    };
    services.player_entity = [this](PlayerId id) {
        const auto* player = find(id);
        return player ? player->entity : EntityId{};
    };
    services.list_entities = [this](std::optional<WorldId> world) {
        std::vector<Entity> result;
        for (const auto& [id, entry] : entities.entries()) {
            if (!world || entry.world == *world) result.push_back(describe(id, entry));
        }
        std::sort(result.begin(), result.end(), [](const Entity& left, const Entity& right) {
            return left.id < right.id;
        });
        return result;
    };
    services.teleport = [this](PlayerId id, WorldId world, const EntityState& state) {
        return relocate(id, world, state, true);
    };
    services.create_object = [this](WorldId world, const EntityState& state) { return create_object(world, state, 0); };
    services.update_object = [this](EntityId id, const EntityState& state) { return update_object(id, state); };
    services.destroy_object = [this](EntityId id) { return destroy_object(id); };
    services.message = [this](PlayerId id, std::string_view text) { return message(id, text); };
    services.emit_remote = [this](std::string_view resource, std::string_view name,
                                  PlayerId id, const script::Values& arguments) {
        auto* player = find(id);
        if (!player || !resources.ready(id)) return false;
        const auto packet = pack(wire::ScriptEvent{resources.generation(), std::string(resource),
                                                       std::string(name), arguments});
        return transmit(*player, wire::Channel::resources, packet) == EnetTransport::Send::sent;
    };
    services.capability = [this](std::string_view name) { return script_adapter.supports(name); };
    services.log = [this](std::string_view line) {
        log.write("lua", line);
        std::clog << "Lua: " << line << '\n';
    };
    services.trace = [this](std::string_view resource, std::string_view operation) {
        log.write("lua.call", resource, operation);
    };
    services.adapter_functions = script_adapter.functions();
    scripts = std::make_unique<script::ScriptHost>(true, std::move(services));

    for (auto& entry : plan.resources) {
        if (entry.scripts.empty()) continue;
        std::vector<script::ScriptSource> sources;
        sources.reserve(entry.scripts.size());
        for (auto& source : entry.scripts) sources.push_back({std::move(source.name), std::move(source.text)});
        if (!scripts->start(entry.name, sources, entry.permissions)) {
            diagnostic = "Unable to start Lua resource " + entry.name;
            stop_scripts();
            return false;
        }
    }
    resources.publish(std::move(plan));
    diagnostic.clear();
    log.write("server", "Resources ready, generation", std::to_string(resources.generation()));
    std::clog << "Resources ready, generation " << resources.generation() << std::endl;
    return true;
}

void ServerSession::Impl::stop_scripts()
{
    // Detach before cleanup invokes entity services back into the session.
    auto previous = std::move(scripts);
    if (previous) previous->stop_all();
}

void ServerSession::Impl::check_script_health()
{
    if (!scripts) return;
    const auto failed = scripts->failure();
    if (!failed) return;
    diagnostic = "Required Lua resource failed: " + std::string(*failed);
    resources.unpublish();
    stop_scripts();
    for (auto& entry : peers) close(entry.second, Error::server_shutdown, true);
    std::clog << diagnostic << std::endl;
    log.write("server", diagnostic);
}

void ServerSession::Impl::stop_resources()
{
    resources.stop();
    stop_scripts();
    script_adapter.reset();
    loaded_server_adapter.clear();
}

void ServerSession::Impl::poll_resource_reload()
{
    try {
        auto prepared = resources.poll_reload();
        if (!prepared) return;
        if (prepared->configuration.server_adapter != loaded_server_adapter) {
            diagnostic = "Changing the server adapter requires restarting the server";
        } else if (validate_resource_capabilities(prepared->plan)) {
            // Finish the previous publication and own all script cleanup before starting its replacement.
            resources.unpublish();
            for (auto& entry : peers) close(entry.second, Error::server_shutdown, true);
            if (scripts) scripts->flush_events();
            stop_scripts();
            if (activate_resources(std::move(prepared->plan))) return;
        }
    } catch (const std::exception& error) {
        diagnostic = error.what();
        if (!resources.admitting()) stop_scripts();
    }
    std::clog << "Resource restart failed: " << diagnostic << std::endl;
    log.write("server", "Resource restart failed", diagnostic);
}

void ServerSession::Impl::send_initial_worlds()
{
    if (!resources.admitting()) return;
    for (auto& [peer, player] : peers) {
        if (player.closing || !player.initial_world_events ||
            (scripts && scripts->events_pending(*player.initial_world_events))) continue;
        const auto* entity = entities.find(player.entity);
        if (!entity) continue;
        if (send(player, wire::Channel::control,
                 pack(wire::ResourceInitialWorld{resources.generation(), entity->world_generation}))) {
            player.initial_world_events.reset();
        } else {
            close(player, Error::transport, false);
        }
    }
}

EntityId ServerSession::Impl::create_object(WorldId world, const EntityState& state, PlayerId owner)
{
    if (!running || entities.entries().size() - players.size() >= max_objects ||
        !wire::valid_state(state, config.position_limit)) return 0;
    if (owner) {
        const auto* player = find(owner);
        if (!player || entities.find(player->entity)->world != world) return 0;
    }
    const auto id = entities.create(world, EntityKind::object, state, owner);
    if (id) script_event("entityCreated", id);
    return id;
}

bool ServerSession::Impl::update_object(EntityId id, const EntityState& state)
{
    auto* entry = entities.find(id);
    if (!running || !entry || entry->kind != EntityKind::object ||
        !wire::valid_state(state, config.position_limit)) return false;
    entry->state = state;
    return true;
}

bool ServerSession::Impl::destroy_object(EntityId id)
{
    const auto* entry = entities.find(id);
    if (!entry || entry->kind != EntityKind::object) return false;
    script_event("entityDestroyed", id);
    entities.erase(id);
    return true;
}

void ServerSession::Impl::erase_owned(PlayerId id, EntityId keep)
{
    if (scripts) {
        for (const auto& [entity, entry] : entities.entries()) {
            if (entry.owner == id && entity != keep) script_event("entityDestroyed", entity);
        }
    }
    entities.erase_owned(id, keep);
}

void ServerSession::Impl::script_event(std::string_view event, EntityId id)
{
    if (!scripts) return;
    if (const auto* entry = entities.find(id)) {
        const auto snapshot = describe(id, *entry);
        scripts->emit(event, &snapshot);
    }
}

bool ServerSession::Impl::relocate(PlayerId id, WorldId world, const EntityState& state, bool same_world)
{
    auto* player = find(id);
    if (!running || !player || !wire::valid_state(state, config.position_limit)) return false;
    auto& entry = *entities.find(player->entity);
    const bool changed_world = entry.world != world;
    if (!changed_world && (!same_world || !player->resource_capable)) return false;

    auto moved = describe(player->entity, entry);
    moved.world = world;
    moved.state = state;
    const auto generation = entry.world_generation + 1;
    if (!send(*player, wire::Channel::control, pack(wire::WorldChanged{generation, moved}))) {
        close(*player, Error::transport, false);
        return false;
    }

    if (changed_world) erase_owned(id, player->entity);
    entry.world = world;
    entry.state = state;
    entry.world_generation = generation;
    player->visible.clear();
    player->visibility_tick = 0;
    player->confirmed = {};
    player->pending_baseline = {};
    player->next_baseline_send = {};
    player->pending.reset();
    player->last_sequence.reset();
    player->inputs.clear();
    player->processed_input = 0;
    player->state_at = ServerClock::now();
    return true;
}

bool ServerSession::Impl::message(PlayerId id, std::string_view text)
{
    auto* player = find(id);
    if (!running || !player || text.size() > max_chat_bytes || !wire::allowed_text(text)) return false;
    return send(*player, wire::Channel::chat,
                pack(wire::Chat{{{server_message_sender, "Server"}, std::string(text)}}));
}

void ServerSession::Impl::receive_resource(ServerPlayer& player, wire::Kind kind, PacketReader& reader,
                                            ServerClock::time_point now)
{
    const auto id = player.info.id;
    if (!player.resource_capable || !resources.catalog_sent(id)) {
        invalid(player);
        return;
    }
    if (kind == wire::Kind::resource_file_request) {
        wire::ResourceFileRequest request;
        if (!wire::unpack(reader, request) || !resources.request_file(id, request, now)) invalid(player);
    } else if (kind == wire::Kind::resource_ready) {
        wire::ResourceReady ready;
        if (player.initial_world_events || !wire::unpack(reader, ready) ||
            !resources.acknowledge(id, ready, now)) invalid(player);
    } else if (kind == wire::Kind::script_event) {
        wire::ScriptEvent event;
        if (!wire::unpack(reader, event)) {
            invalid(player);
            return;
        }
        if (!player.script_limit.take(now)) {
            reject(player, Error::rate_limited);
            return;
        }
        if (!resources.ready(id) || event.generation != resources.generation() ||
            (callbacks.allow_script_event && !callbacks.allow_script_event(player.info, event.resource, event.name)) ||
            !scripts || scripts->remote(event.resource, event.name, id, std::move(event.arguments)) ==
                            script::RemoteResult::not_found)
            reject(player, Error::denied);
    } else {
        invalid(player);
    }
}

}
