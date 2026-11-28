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
#include "synchronization/entity_interpolation.hpp"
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
    mp::PacketReader truncated(bytes.data() + 2, bytes.size() - 3);
    CHECK(!mp::wire::unpack(truncated, decoded));
    bytes.push_back(0);
    mp::PacketReader trailing(bytes.data() + 2, bytes.size() - 2);
    CHECK(!mp::wire::unpack(trailing, decoded));
}

void protocol()
{
    using namespace mp::wire;
    auto state = from_player_state({{10, -4, 0.5f}, 0.25f});
    state.velocity = {1, 2, 3};
    state.animation = 9;
    const mp::Entity local{9, 0, mp::EntityKind::player, state, {2, "local"}};
    const mp::Entity object{10, 0, mp::EntityKind::object, state, {}};
    roundtrip(Hello{mp::protocol_version, u8"Игрок"});
    const std::vector<std::uint8_t> v4_hello{1, 0, 4, 0, 1, 0, 'A', 1};
    CHECK(pack(Hello{mp::protocol_version, "A", true}).bytes() == v4_hello);
    CHECK(pack(Hello{mp::protocol_version, "A", true}, true).bytes() == v4_hello);
    roundtrip(Welcome{{2, 1000}, {0, local}});
    roundtrip(WorldChanged{1, local});
    roundtrip(Rejection{mp::Error::server_full});
    roundtrip(Movement{23, 1, state});
    roundtrip(InputBatch{1, 7, {{{1, 2}}, {{}}}});
    roundtrip(InputState{1, 8, 7, state});
    roundtrip(BaselineControl{1, 80, 3});
    roundtrip(Snapshot{94, 1, {{10, state}}, 90, 3, 0, 2});
    const Snapshot static_delta{94, 1, {{10, state, 0}}, 90, 3};
    const Snapshot full_update{94, 1, {{10, state}}, 90};
    roundtrip(static_delta);
    CHECK(pack(static_delta).bytes().size() < pack(full_update).bytes().size());
    CHECK(pack(InputBatch{0, 1, {{{std::vector<std::uint8_t>(mp::max_input_bytes + 1)}}}}).bytes().empty());
    auto changed = state;
    changed.velocity[1] += 5;
    changed.animation = 2;
    const auto mask = changed_state_fields(state, changed);
    auto reconstructed = state;
    apply_state_fields(reconstructed, changed, mask);
    CHECK(!changed_state_fields(reconstructed, changed));

    roundtrip(ChatRequest{1, u8"Привет"});
    roundtrip(ChatReply{{1, {}}});
    roundtrip(ChatReply{{2, mp::Error::rate_limited}});
    CHECK(pack(ChatRequest{0, "missing id"}).bytes().empty());
    CHECK(pack(ChatRequest{1, "\t"}).bytes().empty());
    const mp::ChatMessage chat{{31, "player"}, "hello"};
    roundtrip(Chat{chat});
    roundtrip(Visibility{90, {7, 8}, {local, object}});
    roundtrip(Snapshot{94, 1, {{10, state}, {9, state}}});

    Snapshot full{10, 1, std::vector<Sample>(samples_per_packet, {1, state})};
    CHECK(pack(full).bytes().size() <= mp::max_packet_bytes);
    full.entities.push_back({1, state});
    CHECK(pack(full).bytes().empty());

    auto bytes = pack(Movement{1, 0, state}).bytes();
    const std::vector<std::uint8_t> nan{0, 0, 0xc0, 0x7f};
    std::copy(nan.begin(), nan.end(), bytes.begin() + 10);
    mp::PacketReader invalid_float(bytes.data() + 2, bytes.size() - 2);
    Movement decoded;
    CHECK(!unpack(invalid_float, decoded));
    CHECK(!valid_state(mp::PlayerState{{0, 0, 0}, std::numeric_limits<float>::quiet_NaN()}, 100));
    CHECK(!valid_state(mp::PlayerState{{10, 0, 0}, 0}, 9));
    auto invalid = state;
    invalid.rotation = {};
    CHECK(!valid_state(invalid, 100));
    CHECK(pack(Movement{1, 0, invalid}).bytes().empty());
    invalid = state;
    invalid.velocity[0] = std::numeric_limits<float>::infinity();
    CHECK(!valid_state(invalid, 100));
    auto invalid_kind = pack(Visibility{90, {}, {object}}).bytes();
    invalid_kind[visibility_header_bytes + sizeof(mp::EntityId) + sizeof(mp::WorldId)] = 255;
    mp::PacketReader entity_reader(invalid_kind.data() + 2, invalid_kind.size() - 2);
    Visibility visibility;
    CHECK(!unpack(entity_reader, visibility));
    auto max_player = local;
    max_player.player.nickname.assign(mp::max_nickname_bytes, 'x');
    Visibility many{90, {}, std::vector<mp::Entity>(spawns_per_packet, max_player)};
    CHECK(pack(many).valid() && !pack(many).bytes().empty());
    many.added.push_back(max_player);
    CHECK(pack(many).bytes().empty());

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
    mp::EntityInterpolation history;
    mp::SnapshotClock clock;
    const auto now = mp::SnapshotClock::Clock::now();
    CHECK(!history.sample(clock.render_tick(now, 10)));
    history.push(clock.observe(100, now), mp::wire::from_player_state({{0, 0, 0}, 3.10f}));
    auto moving = mp::wire::from_player_state({{4, 0, 0}, -3.10f});
    moving.animation = 1;
    moving.velocity[0] = 4;
    history.push(clock.observe(104, now + 200ms), moving); // Snapshot 102 never arrived.
    history.push(clock.observe(102, now + 210ms), mp::wire::from_player_state({{99, 0, 0}, 0}));
    const auto middle = history.sample(clock.render_tick(now + 250ms, 10));
    CHECK(middle && middle->position[0] > 1.99f && middle->position[0] < 2.01f);
    CHECK(std::abs(mp::wire::to_player_state(*middle).yaw) > 3.12f);
    CHECK(middle->velocity[0] > 1.99f && middle->velocity[0] < 2.01f && middle->animation == 0);
    const auto held = history.sample(clock.render_tick(now + 1s, 10));
    CHECK(held && held->position[0] == 4 && held->animation == 1);

    mp::VisibilityQuery query;
    mp::VisibilityQuery::Candidates candidates;
    for (mp::PlayerId id = 67; id > 0; --id) candidates.push_back({id, {}});
    std::vector<mp::PlayerId> selected;
    query.nearest(1, {}, candidates, mp::max_visible_players, selected);
    CHECK(selected.size() == mp::max_visible_players && selected.front() == 2 && selected.back() == 65);
    const mp::VisibilityQuery::Position moved{10, 0, 0};
    candidates.front().second = moved;
    query.nearest(1, moved, candidates, mp::max_visible_players, selected);
    CHECK(selected.size() == mp::max_visible_players && selected.back() == 67);
}

}

int main()
{
    protocol();
    extensions();
    replication();
}
