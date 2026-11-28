#include "check.hpp"

#include "protocol/custom.hpp"
#include "protocol/message_codec.hpp"
#include "protocol/messages/chat.hpp"
#include "protocol/messages/chat_request.hpp"
#include "protocol/messages/hello.hpp"
#include "protocol/messages/movement.hpp"
#include "protocol/messages/rejection.hpp"
#include "protocol/messages/snapshot.hpp"
#include "protocol/messages/visibility.hpp"
#include "protocol/messages/welcome.hpp"
#include "protocol/validation.hpp"
#include "synchronization/player_interpolation.hpp"
#include "streaming/visibility_query.hpp"

#include <algorithm>
#include <cmath>
#include <limits>

namespace {

template<class T>
void roundtrip(const T& value)
{
    auto bytes = mp::wire::pack(value).bytes();
    CHECK(bytes.size() >= 2);
    CHECK(bytes[0] == static_cast<std::uint16_t>(T::kind) && bytes[1] == 0);

    for (std::size_t length = 0; length < bytes.size() - 2; ++length) {
        mp::PacketReader truncated(bytes.data() + 2, length);
        T decoded;
        CHECK(!mp::wire::unpack(truncated, decoded));
    }
    mp::PacketReader reader(bytes.data() + 2, bytes.size() - 2);
    T decoded;
    CHECK(mp::wire::unpack(reader, decoded));
    CHECK(mp::wire::pack(decoded).bytes() == bytes);
    bytes.push_back(0);
    mp::PacketReader trailing(bytes.data() + 2, bytes.size() - 2);
    CHECK(!mp::wire::unpack(trailing, decoded));
}

void protocol()
{
    using namespace mp::wire;
    const mp::PlayerState state{{10, -4, 0.5f}, 0.25f};
    roundtrip(Hello{mp::protocol_version, u8"Игрок"});
    roundtrip(Welcome{{2, 1000}});
    roundtrip(Rejection{mp::Error::server_full});
    roundtrip(Movement{23, state});
    roundtrip(ChatRequest{u8"Привет"});
    roundtrip(Chat{{{31, "player"}, "hello"}});
    roundtrip(Visibility{90, {7, 8}, {{9, "a"}, {10, "b"}}});
    roundtrip(Snapshot{94, {{10, state}, {9, state}}});

    Snapshot full{10, std::vector<Sample>(samples_per_packet, {1, state})};
    CHECK(pack(full).bytes().size() <= mp::max_packet_bytes);
    full.players.push_back({1, state});
    CHECK(pack(full).bytes().empty());

    auto bytes = pack(Movement{1, state}).bytes();
    const std::vector<std::uint8_t> nan{0, 0, 0xc0, 0x7f};
    std::copy(nan.begin(), nan.end(), bytes.begin() + 6);
    mp::PacketReader invalid_float(bytes.data() + 2, bytes.size() - 2);
    Movement decoded;
    CHECK(!unpack(invalid_float, decoded));
    CHECK(!valid_state({{0, 0, 0}, std::numeric_limits<float>::quiet_NaN()}, 100));
    CHECK(!valid_state({{10, 0, 0}, 0}, 9));

    for (const auto* invalid : {"\xc0\x80", "\xed\xa0\x80", "\xf4\x90\x80\x80", "\x80", "\xe2\x82"}) {
        mp::PacketWriter rejected;
        CHECK(!rejected.utf8(invalid, 32));
    }

    const std::uint8_t invalid_utf8[]{2, 0, 0xc0, 0x80};
    mp::PacketReader text(invalid_utf8, sizeof(invalid_utf8));
    std::string output;
    CHECK(!text.utf8(output, mp::max_chat_bytes));
    CHECK(!text.done());
    CHECK(newer(0, std::numeric_limits<std::uint32_t>::max()));
    CHECK(!newer(2, 2));
    CHECK(!newer(1, 2));
}

void extensions()
{
    mp::PacketRegistry registry;
    const auto id = mp::first_custom_packet;
    unsigned handled = 0;
    const auto add = [&](std::uint16_t kind) {
        return registry.add<std::uint32_t>(kind, mp::Direction::client_to_server,
            [](mp::PacketWriter& writer, const auto& value) { return writer.u32(value); },
            [](mp::PacketReader& reader, auto& value) { return reader.u32(value); },
            [&](mp::PlayerId sender, const auto& value) { CHECK(sender == 17); handled = value; });
    };
    CHECK(!add(id - 1));
    CHECK(add(id));
    CHECK(!add(id));
    CHECK(mp::wire::pack_custom(registry, mp::Direction::server_to_client, id, std::uint32_t{42}).bytes().empty());
    CHECK(mp::wire::pack_custom(registry, mp::Direction::client_to_server, id, std::string("wrong type")).bytes().empty());
    const auto data = mp::wire::pack_custom(registry, mp::Direction::client_to_server, id, std::uint32_t{42}).bytes();
    CHECK(data.size() == 6);
    mp::PacketReader reader(data.data() + 2, data.size() - 2);
    CHECK(!mp::wire::dispatch_custom(registry, mp::Direction::server_to_client, id, 17, reader));
    CHECK(!mp::wire::dispatch_custom(registry, mp::Direction::client_to_server, id + 1, 17, reader));
    CHECK(handled == 0);
    CHECK(mp::wire::dispatch_custom(registry, mp::Direction::client_to_server, id, 17, reader));
    CHECK(handled == 42);
}

void replication()
{
    using namespace std::chrono_literals;
    mp::PlayerInterpolation history(100);
    const auto now = mp::PlayerInterpolation::Clock::now();
    history.push(98, {{99, 0, 0}, 0}, now);
    CHECK(!history.sample(now));
    history.push(100, {{0, 0, 0}, 3.10f}, now);
    history.push(104, {{4, 0, 0}, -3.10f}, now + 200ms); // Snapshot 102 never arrived.
    history.push(102, {{99, 0, 0}, 0}, now + 210ms);
    const auto middle = history.sample(now + 250ms);
    CHECK(middle && middle->position[0] > 1.99f && middle->position[0] < 2.01f);
    CHECK(std::abs(middle->yaw) > 3.12f);
    const auto held = history.sample(now + 1s);
    CHECK(held && held->position[0] == 4);

    mp::VisibilityQuery query;
    std::vector<std::pair<mp::PlayerId, mp::PlayerState>> candidates;
    for (mp::PlayerId id = 67; id > 0; --id) candidates.push_back({id, {}});
    std::vector<mp::PlayerId> selected;
    query.nearest(1, {}, candidates, selected);
    CHECK(selected.size() == mp::max_visible_players && selected.front() == 2 && selected.back() == 65);
    const mp::PlayerState moved{{10, 0, 0}, 0};
    candidates.front().second = moved;
    query.nearest(1, moved, candidates, selected);
    CHECK(selected.size() == mp::max_visible_players && selected.back() == 67);
}

}

int main()
{
    protocol();
    extensions();
    replication();
}
