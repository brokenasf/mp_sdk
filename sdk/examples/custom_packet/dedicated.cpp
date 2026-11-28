#include "ping.hpp"
#include "console.hpp"

#include <cmath>

namespace {

class ExampleRules final : public mp::ServerRules {
public:
    bool allow_movement(const mp::PlayerInfo&, const mp::PlayerState* previous,
                        const mp::PlayerState& movement, std::chrono::milliseconds elapsed) override
    {
        if (!previous) return true;
        const auto distance = std::hypot(
            movement.position[0] - previous->position[0],
            movement.position[1] - previous->position[1],
            movement.position[2] - previous->position[2]);
        return distance <= 1.0 + std::chrono::duration<double>(elapsed).count() * 15.0;
    }
};

}

int main(int argc, char** argv)
{
    mp::ServerSession* server = nullptr;
    mp::PacketRegistry packets;
    if (!example::register_ping(packets, [&](mp::PlayerId sender, const example::Ping& ping) {
        server->send_packet(sender, example::ping_packet, ping);
    })) return 1;
    return run_dedicated(argc, argv, std::make_unique<ExampleRules>(), std::move(packets), &server);
}
