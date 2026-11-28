#include "check.hpp"

#include <mp/client/client_session.hpp>
#include <mp/server/server_session.hpp>
#include "network/enet/enet_transport.hpp"
#include "protocol/messages/chat.hpp"
#include "protocol/message_codec.hpp"
#include "protocol/messages/chat_request.hpp"
#include "protocol/messages/hello.hpp"
#include "protocol/messages/movement.hpp"
#include "protocol/messages/rejection.hpp"
#include "protocol/messages/welcome.hpp"
#include "protocol/messages/snapshot.hpp"
#include "protocol/messages/visibility.hpp"
#include "protocol/validation.hpp"

#include <algorithm>
#include <cmath>
#include <map>
#include <memory>
#include <set>
#include <thread>

namespace {

using namespace std::chrono_literals;
using Clock = std::chrono::steady_clock;
constexpr auto ping = mp::first_custom_packet;
constexpr auto server_only = ping + 1;

mp::ServerConfig config(std::uint16_t capacity)
{
    return {"127.0.0.1", 0, capacity, 1000.0f};
}

template<class Pump, class Until>
void run(Pump pump, Until until, std::chrono::milliseconds timeout = 5000ms)
{
    const auto deadline = Clock::now() + timeout;
    while (!until() && Clock::now() < deadline) {
        pump();
        std::this_thread::sleep_for(1ms);
    }
    CHECK(until());
}

void add(mp::PacketRegistry& packets, std::uint16_t kind, mp::Direction direction,
         std::function<void(mp::PlayerId, const std::uint32_t&)> handle)
{
    CHECK(packets.add<std::uint32_t>(kind, direction,
        [](mp::PacketWriter& writer, auto value) { return writer.u32(value); },
        [](mp::PacketReader& reader, auto& value) { return reader.u32(value); },
        std::move(handle)));
}

struct TestClient {
    explicit TestClient(mp::PacketRegistry packets = {}) : client(callbacks(), std::move(packets)) {}

    mp::ClientCallbacks callbacks()
    {
        mp::ClientCallbacks result;
        result.spawned = [&](const mp::PlayerInfo& info) {
            CHECK(visible.insert(info.id).second);
            CHECK(visible.size() <= mp::max_visible_players);
        };
        result.despawned = [&](mp::PlayerId id) {
            CHECK(visible.erase(id) == 1);
            lost.insert(id);
        };
        result.remote_state = [&](mp::PlayerId id, const mp::PlayerState& state) {
            CHECK(visible.count(id));
            states[id] = state;
        };
        result.chat = [&](const mp::ChatMessage& message) { messages.push_back(message); };
        result.error = [&](mp::Error error) { errors.push_back(error); };
        result.disconnected = [&] { ++disconnects; };
        return result;
    }

    std::set<mp::PlayerId> visible, lost;
    std::map<mp::PlayerId, mp::PlayerState> states;
    std::vector<mp::ChatMessage> messages;
    std::vector<mp::Error> errors;
    unsigned disconnects{};
    mp::ClientSession client;
};

class Rules final : public mp::ServerRules {
public:
    bool allow_join(std::string_view nickname) override { return nickname != "blocked"; }
    bool allow_movement(const mp::PlayerInfo&, const mp::PlayerState*, const mp::PlayerState& state,
                        std::chrono::milliseconds) override { return state.position[0] <= 100.0f; }
    bool allow_chat(const mp::PlayerInfo&, std::string_view message) override { return message != "denied"; }
};

void raw_rejection(mp::ServerSession& server, const mp::PacketWriter& bytes, mp::Error expected)
{
    mp::EnetTransport raw;
    const auto id = raw.connect("127.0.0.1", server.port());
    CHECK(id);
    bool confirmed = false;
    bool disconnected = false;
    run([&] {
        server.tick();
        mp::EnetTransport::Event event;
        while (raw.poll(event) > 0) {
            if (event.type == mp::EnetTransport::Event::Type::connected) {
                CHECK(raw.send(id, mp::wire::Channel::control, bytes) == mp::EnetTransport::Send::sent);
            } else if (event.type == mp::EnetTransport::Event::Type::received) {
                mp::PacketReader reader(event.bytes.data(), event.size);
                std::uint16_t kind;
                mp::wire::Rejection reply;
                CHECK(reader.u16(kind) && kind == static_cast<unsigned>(mp::wire::Kind::rejection));
                CHECK(mp::wire::unpack(reader, reply) && reply.error == expected);
                confirmed = true;
            } else {
                disconnected = true;
            }
        }
        raw.flush();
    }, [&] { return confirmed && disconnected; });
}

void session()
{
    mp::ServerSession* running = nullptr;
    std::uint32_t ping_value = 0;
    bool forbidden = false;
    mp::PacketRegistry server_packets;
    add(server_packets, ping, mp::Direction::both, [&](mp::PlayerId id, const auto& value) {
        CHECK(running->send_packet(id, ping, value));
    });
    add(server_packets, server_only, mp::Direction::server_to_client, [&](auto, const auto&) { forbidden = true; });
    std::vector<mp::PlayerId> joined;
    std::set<mp::PlayerId> active;
    std::set<mp::PlayerId> left;
    mp::ServerCallbacks callbacks;
    callbacks.connected = [&](const mp::PlayerInfo& player) {
        CHECK(player.id && !player.nickname.empty());
        CHECK(active.insert(player.id).second);
        joined.push_back(player.id);
        CHECK(running->metrics().active_players == active.size());
    };
    callbacks.disconnected = [&](const mp::PlayerInfo& player) {
        CHECK(!player.nickname.empty() && active.erase(player.id) == 1);
        CHECK(left.insert(player.id).second);
        CHECK(running->metrics().active_players == active.size());
        CHECK(!running->send_packet(player.id, ping, std::uint32_t{42}));
    };
    mp::ServerSession server(config(2), std::make_unique<Rules>(), std::move(server_packets), std::move(callbacks));
    running = &server;
    CHECK(server.start() && server.port());

    raw_rejection(server, mp::wire::pack(mp::wire::Hello{1, "version"}), mp::Error::incompatible_protocol);
    raw_rejection(server, mp::wire::pack(mp::wire::Hello{mp::protocol_version, ""}), mp::Error::invalid_nickname);
    raw_rejection(server, mp::wire::pack(mp::wire::Hello{mp::protocol_version, "blocked"}), mp::Error::denied);
    raw_rejection(server, mp::wire::pack(mp::wire::ChatRequest{"early"}), mp::Error::invalid_packet);
    CHECK(joined.empty() && left.empty());

    mp::PacketRegistry client_packets;
    add(client_packets, ping, mp::Direction::both, [&](auto, const auto& value) { ping_value = value; });
    add(client_packets, server_only, mp::Direction::both, [](auto, const auto&) {});
    TestClient first(std::move(client_packets)), second;
    const auto pump = [&] {
        server.tick();
        first.client.tick();
        second.client.tick();
    };

    CHECK(first.client.connect("127.0.0.1", server.port(), "one"));
    CHECK(!first.client.send_chat("too early"));
    CHECK(second.client.connect("127.0.0.1", server.port(), "two"));
    run(pump, [&] { return first.client.player() && second.client.player(); });

    const auto one = first.client.player();
    const auto two = second.client.player();
    CHECK(one != two && server.metrics().active_players == 2);
    raw_rejection(server, mp::wire::pack(mp::wire::Hello{mp::protocol_version, "full"}), mp::Error::server_full);
    CHECK((active == std::set{one, two}) && joined.size() == 2 && left.empty());

    first.client.send_state({});
    second.client.send_state({{15, 4, 0}, 0.25f});
    CHECK(first.client.send_packet(ping, std::uint32_t{42}));
    CHECK(first.client.send_packet(server_only, std::uint32_t{88}));
    CHECK(first.client.send_chat("denied"));
    CHECK(first.client.send_chat("hello"));
    CHECK(first.client.send_chat("too frequent"));
    run(pump, [&] {
        return first.states.count(two) && first.states.at(two).position[0] == 15 &&
               second.states.count(one) && first.messages.size() == 1 && second.messages.size() == 1 &&
               first.errors.size() == 2 && ping_value == 42;
    });
    CHECK(!forbidden);
    CHECK(first.states.at(two).position[0] == 15);
    CHECK(second.messages[0].sender.id == one && second.messages[0].sender.nickname == "one");
    CHECK(second.messages[0].text == "hello");
    CHECK(first.errors[0] == mp::Error::denied && first.errors[1] == mp::Error::rate_limited);

    second.client.send_state({{101, 0, 0}, 0});
    const auto denied_index = static_cast<unsigned>(mp::Error::denied);
    const auto denials = server.metrics().rejections[denied_index];
    run(pump, [&] { return server.metrics().rejections[denied_index] > denials; });
    CHECK(first.states.at(two).position[0] == 15);

    second.client.disconnect();
    run(pump, [&] { return second.disconnects == 1 && first.lost.count(two); });
    CHECK(server.metrics().active_players == 1);
    CHECK(left == std::set{two});
    CHECK(second.client.connect("127.0.0.1", server.port(), "two again"));
    run(pump, [&] { return second.client.player() != 0; });
    CHECK(second.client.player() != two);
    const auto replacement = second.client.player();
    server.stop();
    server.stop();
    CHECK((left == std::set{one, two, replacement}) && active.empty() && joined.size() == 3);
    run(pump, [&] { return first.disconnects == 1 && second.disconnects == 2; });
    CHECK(!server.port() && server.start());
    server.stop();
}

void malformed_session()
{
    unsigned disconnects = 0;
    mp::ServerCallbacks callbacks;
    callbacks.disconnected = [&](const mp::PlayerInfo&) { ++disconnects; };
    mp::ServerSession server(config(1), {}, {}, std::move(callbacks));
    CHECK(server.start());
    mp::EnetTransport raw;
    const auto peer = raw.connect("127.0.0.1", server.port());
    CHECK(peer);
    mp::EntityId admitted{};
    mp::PlayerId player{};
    std::uint32_t world_generation{};
    bool disconnected = false;
    std::vector<mp::Error> errors;
    std::vector<std::string> messages;
    const auto send = [&](mp::wire::Channel channel, const mp::PacketWriter& packet) {
        CHECK(raw.send(peer, channel, packet) == mp::EnetTransport::Send::sent);
    };
    const auto pump = [&] {
        server.tick();
        mp::EnetTransport::Event event;
        while (raw.poll(event) > 0) {
            if (event.type == mp::EnetTransport::Event::Type::connected) {
                send(mp::wire::Channel::control, mp::wire::pack(mp::wire::Hello{mp::protocol_version, "sender"}));
            } else if (event.type == mp::EnetTransport::Event::Type::received) {
                mp::PacketReader reader(event.bytes.data(), event.size);
                std::uint16_t kind;
                CHECK(reader.u16(kind));
                switch (static_cast<mp::wire::Kind>(kind)) {
                case mp::wire::Kind::welcome: {
                    mp::wire::Welcome reply;
                    CHECK(mp::wire::unpack(reader, reply));
                    admitted = reply.world.local.id;
                    player = reply.session.player;
                    break;
                }
                case mp::wire::Kind::rejection: {
                    mp::wire::Rejection reply;
                    CHECK(mp::wire::unpack(reader, reply));
                    errors.push_back(reply.error);
                    break;
                }
                case mp::wire::Kind::chat_message: {
                    mp::wire::Chat reply;
                    CHECK(mp::wire::unpack(reader, reply));
                    messages.push_back(reply.message.text);
                    break;
                }
                case mp::wire::Kind::world_changed: {
                    mp::wire::WorldChanged world;
                    CHECK(mp::wire::unpack(reader, world));
                    world_generation = world.generation;
                    break;
                }
                case mp::wire::Kind::visibility:
                case mp::wire::Kind::snapshot: break;
                default: CHECK(false);
                }
            } else {
                disconnected = true;
            }
        }
        raw.flush();
    };
    run(pump, [&] { return admitted; });
    const auto invalid_packet = static_cast<std::size_t>(mp::Error::invalid_packet);
    mp::PacketWriter truncated;
    CHECK(truncated.u16(static_cast<std::uint16_t>(mp::wire::Kind::chat_request)) && truncated.u16(5) && truncated.u8('h'));
    send(mp::wire::Channel::chat, truncated);
    run(pump, [&] { return !errors.empty(); });
    CHECK(errors == std::vector{mp::Error::invalid_packet} && messages.empty());
    CHECK(server.metrics().rejections[invalid_packet] == 1 && server.metrics().active_players == 1);

    send(mp::wire::Channel::chat, mp::wire::pack(mp::wire::ChatRequest{"still connected"}));
    run(pump, [&] { return !messages.empty(); });
    CHECK(messages == std::vector<std::string>{"still connected"});

    const auto target = server.create_object(1);
    CHECK(target && server.set_player_world(player, 1, {}));
    run(pump, [&] { return world_generation == 1; });
    auto proposed = mp::EntityState{};
    proposed.position[0] = 6;

    const auto movement = mp::wire::pack(mp::wire::Movement{1, 1, proposed});
    mp::PacketWriter forged;
    for (const auto byte : movement.bytes()) CHECK(forged.u8(byte));
    CHECK(forged.u32(target)); // Movement has no client-selected entity ID.
    send(mp::wire::Channel::state, forged);
    run(pump, [&] { return server.metrics().rejections[invalid_packet] == 2; });
    CHECK(server.entity(target)->state.position[0] == 0 && server.entity(admitted)->state.position[0] == 0);

    auto old = proposed;
    old.position[0] = 99;
    send(mp::wire::Channel::state, mp::wire::pack(mp::wire::Movement{80, 0, old}));
    send(mp::wire::Channel::state, movement);
    run(pump, [&] { return server.entity(admitted)->state.position[0] == 6; });
    CHECK(server.entity(target)->state.position[0] == 0);

    mp::PacketWriter invalid_header;
    CHECK(invalid_header.u8(0));
    for (unsigned i = 0; i < 8; ++i) send(mp::wire::Channel::control, invalid_header);
    run(pump, [&] { return disconnected; });
    server.stop();
    CHECK(disconnects == 1 && server.metrics().active_players == 0);
}

void restart_after_bind_error()
{
    auto settings = config(1);
    mp::ServerSession owner(settings);
    CHECK(owner.start());
    settings.port = owner.port();
    mp::ServerSession contender(settings);
    CHECK(!contender.start() && !contender.port());
    owner.stop();
    CHECK(contender.start() && contender.port() == settings.port);
    contender.stop();
}

void visibility()
{
    mp::ServerSession server(config(66));
    CHECK(server.start());
    std::vector<std::unique_ptr<TestClient>> clients;
    clients.reserve(66);
    for (unsigned i = 0; i < 66; ++i) {
        auto next = std::make_unique<TestClient>();
        CHECK(next->client.connect("127.0.0.1", server.port(), "observer-" + std::to_string(i)));
        clients.push_back(std::move(next));
    }
    const auto pump = [&] {
        server.tick();
        for (const auto& client : clients) {
            client->client.tick();
            if (client->client.player()) client->client.send_state({});
        }
    };
    auto& observer = *clients.front();
    run(pump, [&] { return server.metrics().active_players == 66 && observer.visible.size() == 64; });
    run(pump, [&] {
        return !observer.visible.count(observer.client.player() == 66 ? 65 : 66);
    });
    const auto removed = observer.client.player() == 66 ? 65u : 66u;
    const auto mover = std::find_if(clients.begin(), clients.end(), [&](const auto& client) {
        return client->client.player() == removed;
    });
    CHECK(mover != clients.end());
    run([&] {
        server.tick();
        for (const auto& client : clients) {
            client->client.tick();
            if (client->client.player()) {
                client->client.send_state(client.get() == &observer || client == *mover
                    ? mp::PlayerState{{10, 0, 0}, 0} : mp::PlayerState{});
            }
        }
    }, [&] { return observer.visible.count(removed) && !observer.lost.empty() && observer.visible.size() == 64; });
    server.stop();
}

struct WorldClient {
    WorldClient() : client(client_callbacks(), {}, callbacks()) {}

    mp::ClientCallbacks client_callbacks()
    {
        mp::ClientCallbacks result;
        result.error = [&](mp::Error error) { errors.push_back(error); };
        return result;
    }

    mp::EntityCallbacks callbacks()
    {
        mp::EntityCallbacks result;
        result.world_changed = [&](const mp::Entity& entity) {
            CHECK(visible.empty() && client.local_entity() == entity.id && client.world() == entity.world);
            local = entity;
            ++world_changes;
        };
        result.spawned = [&](const mp::Entity& entity) {
            CHECK(entity.id != client.local_entity() && entity.world == client.world());
            CHECK(visible.emplace(entity.id, entity).second);
            ++spawns[entity.id];
        };
        result.updated = [&](mp::EntityId id, const mp::EntityState& state) {
            CHECK(visible.count(id));
            visible.at(id).state = state;
        };
        result.despawned = [&](mp::EntityId id) {
            CHECK(visible.erase(id) == 1);
            ++despawns[id];
        };
        return result;
    }

    mp::Entity local;
    unsigned world_changes{};
    std::vector<mp::Error> errors;
    std::map<mp::EntityId, mp::Entity> visible;
    std::map<mp::EntityId, unsigned> spawns, despawns;
    mp::ClientSession client;
};

class WorldRules final : public mp::ServerRules {
public:
    bool allow_entity_movement(const mp::PlayerInfo&, const mp::EntityState*,
                               const mp::EntityState& proposed, std::chrono::milliseconds) override
    {
        return proposed.animation <= 15 && std::abs(proposed.velocity[0]) <= 3;
    }
};

void world_replication()
{
    mp::ServerSession server(config(4), std::make_unique<WorldRules>());
    CHECK(server.start());
    mp::EntityState origin;
    origin.position[0] = 4;
    const auto object = server.create_object(0, origin);
    const auto isolated = server.create_object(1);
    const auto deleted = server.create_object(0);
    CHECK(object && isolated && deleted && server.destroy_object(deleted));
    CHECK(!server.destroy_object(deleted) && !server.update_object(deleted, origin));

    WorldClient first, second, late;
    const auto pump = [&] {
        server.tick();
        first.client.tick();
        second.client.tick();
        late.client.tick();
    };
    CHECK(first.client.connect("127.0.0.1", server.port(), "first"));
    CHECK(second.client.connect("127.0.0.1", server.port(), "second"));
    run(pump, [&] { return first.visible.count(object) && second.visible.count(object); });
    const auto first_entity = first.local.id;
    const auto second_entity = second.local.id;
    const auto second_player = second.client.player();
    CHECK(server.player_entity(second_player) == second_entity);
    CHECK(first_entity != second_entity && server.entity(first_entity)->kind == mp::EntityKind::player);
    CHECK(!first.visible.count(isolated) && !second.visible.count(isolated));
    CHECK(!first.visible.count(deleted) && !second.visible.count(deleted));
    CHECK(!server.update_object(first_entity, origin) && !server.destroy_object(first_entity));
    CHECK(!server.create_object(1, origin, second_player));
    const auto attached = server.create_object(0, {}, second_player);
    CHECK(attached);
    run(pump, [&] { return first.visible.count(attached); });

    auto motion = mp::wire::from_player_state({{8, 0, 0}, 1});
    motion.velocity[0] = 3;
    motion.animation = 15;
    CHECK(second.client.send_local_state(motion));
    run(pump, [&] {
        return first.visible.at(second_entity).state.animation == motion.animation;
    });
    CHECK(first.visible.at(second_entity).state.velocity[0] == 3);
    const auto denied = static_cast<std::size_t>(mp::Error::denied);
    auto invalid_motion = motion;
    invalid_motion.animation = 16;
    CHECK(second.client.send_local_state(invalid_motion));
    run(pump, [&] { return server.metrics().rejections[denied] == 1; });
    invalid_motion.animation = motion.animation;
    invalid_motion.velocity[0] = 4;
    CHECK(second.client.send_local_state(invalid_motion));
    run(pump, [&] { return server.metrics().rejections[denied] == 2; });
    CHECK(server.entity(second_entity)->state.animation == motion.animation);
    CHECK(server.entity(second_entity)->state.velocity == motion.velocity);
    CHECK(std::abs(mp::wire::to_player_state(first.visible.at(second_entity).state).yaw - 1) < 0.001f);

    CHECK(server.update_object(object, motion));
    CHECK(server.set_player_world(second_player, 1, origin));
    CHECK(!server.set_player_world(second_player, 1, origin));
    CHECK(!server.entity(attached));
    run(pump, [&] {
        return second.client.world() == 1 && second.visible.count(isolated) &&
               !first.visible.count(second_entity) && !first.visible.count(attached);
    });
    CHECK(second.local.id == second_entity && second.local.state.position == origin.position);
    CHECK(!second.visible.count(object) && !second.visible.count(first_entity));
    CHECK(first.despawns[second_entity] == 1 && first.despawns[attached] == 1);

    CHECK(late.client.connect("127.0.0.1", server.port(), "late"));
    run(pump, [&] { return late.visible.count(object); });
    CHECK(late.visible.at(object).state.animation == motion.animation);
    CHECK(!late.visible.count(deleted) && !late.visible.count(isolated) && !late.visible.count(second_entity));

    CHECK(server.set_player_world(second_player, 0, motion));
    run(pump, [&] { return first.spawns[second_entity] == 2 && second.visible.count(object); });
    CHECK(first.visible.at(second_entity).state.animation == motion.animation && second.world_changes == 3);

    CHECK(server.set_player_world(second_player, 1, origin));
    CHECK(server.set_player_world(second_player, 0, origin));
    run(pump, [&] { return first.spawns[second_entity] == 3 && second.world_changes == 5; });
    CHECK(first.despawns[second_entity] == 2);
    CHECK(first.visible.at(second_entity).state.position == origin.position);

    const auto owned = server.create_object(0, {}, second_player);
    CHECK(owned);
    run(pump, [&] { return first.visible.count(owned); });
    second.client.disconnect();
    run(pump, [&] { return first.despawns[owned] == 1 && !second.client.local_entity(); });
    CHECK(second.visible.empty() && !server.entity(owned) && !server.entity(second_entity));
    CHECK(server.entity(object));
    CHECK(second.client.connect("127.0.0.1", server.port(), "second again"));
    run(pump, [&] { return second.client.local_entity() && second.visible.count(object); });
    CHECK(second.client.local_entity() > owned && second.client.player() != second_player);

    server.stop();
    CHECK(!server.entity(object) && !server.entity(isolated));
    CHECK(server.start());
    CHECK(server.create_object(0) > owned);
    for (std::size_t i = 1; i < mp::max_objects; ++i) CHECK(server.create_object(1));
    CHECK(!server.create_object(0));
    server.stop();
}

void stale_world_packets()
{
    mp::EnetTransport server;
    CHECK(server.listen("127.0.0.1", 0, 1));
    WorldClient observer;
    CHECK(observer.client.connect("127.0.0.1", server.port(), "observer"));
    const mp::Entity local{1, 0, mp::EntityKind::player, {}, {1, "observer"}};
    const mp::Entity object{2, 0, mp::EntityKind::object, {}, {}};
    mp::PeerId peer{};
    const auto send = [&](mp::wire::Channel channel, const auto& message) {
        CHECK(server.send(peer, channel, mp::wire::pack(message)) == mp::EnetTransport::Send::sent);
        server.flush();
    };
    const auto pump = [&] {
        mp::EnetTransport::Event event;
        while (server.poll(event) > 0) {
            if (event.type == mp::EnetTransport::Event::Type::received && !peer) {
                peer = event.peer;
                send(mp::wire::Channel::control, mp::wire::Welcome{{1, 1}, {0, local}});
            }
        }
        observer.client.tick();
    };
    run(pump, [&] { return observer.client.player() == 1; });
    send(mp::wire::Channel::control, mp::wire::Visibility{10, {}, {object}});
    run(pump, [&] { return observer.visible.count(2); });

    auto moved = local;
    moved.world = 1;
    send(mp::wire::Channel::control, mp::wire::WorldChanged{1, moved});
    run(pump, [&] { return observer.world_changes == 2; });
    CHECK(observer.visible.empty());
    send(mp::wire::Channel::control, mp::wire::WorldChanged{2, local});
    send(mp::wire::Channel::control, mp::wire::Visibility{20, {}, {object}});
    run(pump, [&] { return observer.world_changes == 3 && observer.spawns[2] == 2; });

    mp::EntityState stale;
    stale.animation = 99;
    auto current = stale;
    current.animation = 5;
    send(mp::wire::Channel::state, mp::wire::Snapshot{50, 0, {{2, stale}}});
    send(mp::wire::Channel::state, mp::wire::Snapshot{19, 2, {{2, stale}}});
    send(mp::wire::Channel::state, mp::wire::Snapshot{21, 2, {{2, current}}});
    run([&] {
        pump();
        CHECK(observer.visible.at(2).state.animation != 99);
    }, [&] { return observer.visible.at(2).state.animation == 5; });
    send(mp::wire::Channel::control, mp::wire::Visibility{22, {2}, {}});
    run(pump, [&] { return observer.despawns[2] == 2; });
    send(mp::wire::Channel::state, mp::wire::Snapshot{23, 2, {{2, stale}}});
    send(mp::wire::Channel::control, mp::wire::Visibility{24, {}, {{3, 0, mp::EntityKind::object, {}, {}}}});
    run(pump, [&] { return observer.visible.count(3); });
    CHECK(!observer.visible.count(2));

    const mp::Entity player{4, 0, mp::EntityKind::player, {}, {2, "remote"}};
    send(mp::wire::Channel::control, mp::wire::Visibility{25, {}, {player}});
    run(pump, [&] { return observer.visible.count(4); });
    auto duplicate = player;
    duplicate.id = 5;
    const mp::Entity otherwise_valid{6, 0, mp::EntityKind::object, {}, {}};
    send(mp::wire::Channel::control, mp::wire::Visibility{26, {}, {otherwise_valid, duplicate}});
    run(pump, [&] { return !observer.errors.empty(); });
    CHECK(observer.errors == std::vector{mp::Error::invalid_packet});
    CHECK(observer.visible.empty() && !observer.spawns.count(5) && !observer.spawns.count(6));
}

}

int main()
{
    session();
    malformed_session();
    restart_after_bind_error();
    visibility();
    world_replication();
    stale_world_packets();
}
