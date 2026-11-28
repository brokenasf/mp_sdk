#include "check.hpp"
#include "vehicle_packets.hpp"

#include <mp/client/client_session.hpp>

#include <chrono>
#include <map>
#include <thread>

void test_game_bridge(std::uint16_t port, const char* module);
void test_launcher_bridge(const char* module, const char* event_name);

namespace {

using namespace gta6;
using namespace std::chrono_literals;
using Clock = std::chrono::steady_clock;

struct Client {
    explicit Client(const char* name)
        : session({}, packets(), callbacks()), name(name)
    {
        mp::ClientResourceOptions options;
        options.cache_root = std::filesystem::path(name) / "cache";
        CHECK(session.configure_log(std::string(name) + ".log"));
        CHECK(session.configure_resources(std::move(options)));
    }

    void connect(std::uint16_t port)
    {
        CHECK(session.connect("127.0.0.1", port, name));
    }

    void tick()
    {
        session.tick();
        if (session.resources_ready() && !sent_ready) {
            CHECK(session.send_packet(ready, Ready{}));
            sent_ready = true;
        }
    }

    mp::PacketRegistry packets()
    {
        mp::PacketRegistry registry;
        const auto receive = mp::Direction::server_to_client;
        const auto send = mp::Direction::client_to_server;
        CHECK(add_packet<Ready>(registry, ready, mp::Direction::both,
            [this](mp::PlayerId, const Ready& reply) { ready_ack = reply.version == gta6::protocol_version; }));
        CHECK(add_packet<Vehicle>(registry, vehicle, receive,
            [this](mp::PlayerId, const Vehicle& announcement) { cars[announcement.entity] = announcement; }));
        CHECK(add_packet<Seats>(registry, seats, receive,
            [this](mp::PlayerId, const Seats& update) {
                occupancy[update.entity] = update;
                if (update.requester == session.player()) responses[update.request] = update.accepted != 0;
            }));
        CHECK(add_packet<SeatRequest>(registry, seat_request, send, [](mp::PlayerId, const SeatRequest&) {}));
        CHECK(add_packet<DriverState>(registry, driver_state, send, [](mp::PlayerId, const DriverState&) {}));
        return registry;
    }

    mp::EntityCallbacks callbacks()
    {
        mp::EntityCallbacks result;
        result.spawned = [this](const mp::Entity& entity) { visible[entity.id] = entity.state; };
        result.updated = [this](mp::EntityId id, const mp::EntityState& state) { visible.at(id) = state; };
        result.despawned = [this](mp::EntityId id) { visible.erase(id); };
        return result;
    }

    bool sent_ready{};
    bool ready_ack{};
    std::map<mp::EntityId, Vehicle> cars;
    std::map<mp::EntityId, Seats> occupancy;
    std::map<mp::EntityId, mp::EntityState> visible;
    std::map<std::uint32_t, bool> responses;
    mp::ClientSession session;
    const char* name;
};

template<class Pump, class Until>
void wait(Pump pump, Until until)
{
    const auto deadline = Clock::now() + 5s;
    while (!until() && Clock::now() < deadline) {
        pump();
        std::this_thread::sleep_for(2ms);
    }
    CHECK(until());
}

template<class Pump>
void settle(Pump pump, std::chrono::milliseconds duration = 150ms)
{
    const auto deadline = Clock::now() + duration;
    wait(pump, [&] { return Clock::now() >= deadline; });
}

}

int main(int argc, char** argv)
{
    if (argc == 7 && std::string_view(argv[5]) == "--ready-event") {
        test_launcher_bridge(argv[1], argv[6]);
        return 0;
    }
    CHECK(argc == 4);
    const auto port = static_cast<std::uint16_t>(std::stoul(argv[1]));
    if (std::string_view(argv[2]) == "adapter") {
        test_game_bridge(port, argv[3]);
        return 0;
    }
    Client alice("alice");
    alice.connect(port);
    wait([&] { alice.tick(); }, [&] { return alice.ready_ack; });
    if (std::string_view(argv[2]) == "empty") {
        settle([&] { alice.tick(); });
        CHECK(alice.cars.empty());
        return 0;
    }

    Client bob("bob");
    Client carol("carol");
    bob.connect(port);
    const auto pump = [&] { alice.tick(); bob.tick(); carol.tick(); };
    wait(pump, [&] { return bob.ready_ack && !alice.visible.empty() && !bob.visible.empty(); });
    mp::EntityState walking;
    walking.position[1] = 1.0f;
    walking.velocity[1] = 1.0f;
    CHECK(alice.session.send_local_state(walking));
    wait(pump, [&] { return bob.visible.at(alice.session.local_entity()).position[1] > 0.5f; });
    auto rejected_walk = walking;
    rejected_walk.position[1] = 500.0f;
    CHECK(alice.session.send_local_state(rejected_walk));
    settle(pump, 350ms);
    CHECK(bob.visible.at(alice.session.local_entity()).position[1] < 2.0f);
    rejected_walk = walking;
    rejected_walk.velocity[0] = 100.0f;
    CHECK(alice.session.send_local_state(rejected_walk));
    settle(pump, 350ms);
    CHECK(bob.visible.at(alice.session.local_entity()).velocity[0] < 1.0f);
    CHECK(alice.session.send_chat("/veh"));
    wait(pump, [&] { return alice.cars.size() == 1 && bob.cars.size() == 1; });
    const auto [id, car] = *alice.cars.begin();
    CHECK(car.model_low == 0x87654321 && car.model_high == 0x12345678 && car.seat_count == 2);
    wait(pump, [&] { return alice.visible.count(id) && bob.visible.count(id); });
    CHECK(bob.cars.count(id));
    CHECK(alice.session.send_chat("/veh"));

    CHECK(alice.session.send_packet(seat_request, SeatRequest{id, 1, 0, 1}));
    CHECK(bob.session.send_packet(seat_request, SeatRequest{id, 1, 0, 1}));
    wait(pump, [&] { return alice.responses.count(1) && bob.responses.count(1); });
    CHECK(alice.responses.at(1) != bob.responses.at(1));
    CHECK(alice.cars.size() == 1 && bob.cars.size() == 1);
    auto& driver = alice.responses.at(1) ? alice : bob;
    auto& passenger = alice.responses.at(1) ? bob : alice;
    settle(pump);
    CHECK(passenger.session.send_packet(seat_request, SeatRequest{id, 2, 1, 1}));
    wait(pump, [&] { return passenger.responses.count(2); });
    CHECK(passenger.responses.at(2));

    DriverState update{id, driver.occupancy.at(id).driver_generation, 1, driver.visible.at(id)};
    update.state.position[0] += 1.0f;
    CHECK(driver.session.send_packet(driver_state, update));
    wait(pump, [&] { return passenger.visible.at(id).position[0] > 2.5f; });

    carol.connect(port);
    wait(pump, [&] { return carol.ready_ack && carol.cars.count(id) && carol.visible.count(id) &&
                            carol.occupancy.count(id); });
    CHECK(carol.occupancy.at(id).occupants[0] == driver.session.player());
    CHECK(carol.occupancy.at(id).occupants[1] == passenger.session.player());
    CHECK(carol.session.send_packet(driver_state, DriverState{id, update.generation, 2, {}}));
    driver.session.disconnect();
    wait(pump, [&] { return carol.occupancy.at(id).occupants[0] == 0; });
    CHECK(carol.occupancy.at(id).driver_generation != update.generation);
    CHECK(carol.visible.at(id).position[0] > 2.5f);
    CHECK(carol.cars.count(id));

    CHECK(passenger.session.send_packet(seat_request, SeatRequest{id, 3, 1, 0}));
    wait(pump, [&] { return passenger.responses.count(3) && carol.occupancy.at(id).occupants[1] == 0; });
    CHECK(passenger.responses.at(3));
    CHECK(carol.session.send_packet(seat_request, SeatRequest{id, 1, 0, 1}));
    wait(pump, [&] { return carol.responses.count(1); });
    CHECK(carol.responses.at(1));
    update.sequence = 2;
    update.state.position[0] += 1.0f;
    CHECK(carol.session.send_packet(driver_state, update));
    settle(pump);
    CHECK(passenger.visible.at(id).position[0] < 3.5f);
    update.generation = carol.occupancy.at(id).driver_generation;
    update.sequence = 1;
    CHECK(carol.session.send_packet(driver_state, update));
    wait(pump, [&] { return passenger.visible.at(id).position[0] > 3.5f; });
    passenger.session.disconnect();
    settle(pump);
    CHECK(carol.cars.count(id) && carol.visible.count(id));
}
