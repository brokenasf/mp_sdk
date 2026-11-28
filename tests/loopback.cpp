#include "check.hpp"

#include <mp/client/client_session.hpp>
#include <mp/server/server_session.hpp>
#include "network/enet/enet_transport.hpp"
#include "protocol/message_codec.hpp"
#include "protocol/messages/chat_request.hpp"
#include "protocol/messages/hello.hpp"
#include "protocol/messages/rejection.hpp"

#include <algorithm>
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
    mp::ServerSession server(config(2), std::make_unique<Rules>(), std::move(server_packets));
    running = &server;
    CHECK(server.start() && server.port());

    raw_rejection(server, mp::wire::pack(mp::wire::Hello{65535, "version"}), mp::Error::incompatible_protocol);
    raw_rejection(server, mp::wire::pack(mp::wire::Hello{mp::protocol_version, ""}), mp::Error::invalid_nickname);
    raw_rejection(server, mp::wire::pack(mp::wire::Hello{mp::protocol_version, "blocked"}), mp::Error::denied);
    raw_rejection(server, mp::wire::pack(mp::wire::ChatRequest{"early"}), mp::Error::invalid_packet);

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

    first.client.send_state({});
    second.client.send_state({{15, 4, 0}, 0.25f});
    CHECK(first.client.send_packet(ping, std::uint32_t{42}));
    CHECK(first.client.send_packet(server_only, std::uint32_t{88}));
    CHECK(first.client.send_chat("denied"));
    CHECK(first.client.send_chat("hello"));
    CHECK(first.client.send_chat("too frequent"));
    run(pump, [&] {
        return first.states.count(two) && second.states.count(one) &&
               first.messages.size() == 1 && second.messages.size() == 1 &&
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
    CHECK(second.client.connect("127.0.0.1", server.port(), "two again"));
    run(pump, [&] { return second.client.player() != 0; });
    CHECK(second.client.player() != two);
    server.stop();
    run(pump, [&] { return first.disconnects == 1 && second.disconnects == 2; });
    CHECK(!server.port() && server.start());
    server.stop();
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

}

int main()
{
    session();
    visibility();
}
