#include "server_session_impl.hpp"
#include "protocol/message_codec.hpp"

#include <algorithm>
#include <iterator>

namespace mp {

void ServerSession::Impl::update_visibility()
{
    changes.tick = sequence;
    const auto radius = config.streaming_radius.value_or(std::numeric_limits<float>::infinity());
    const auto radius_squared = static_cast<double>(radius) * radius;
    for (auto& entry : peers) {
        auto& observer = entry.second;
        const auto* local = entities.find(observer.entity);
        if (observer.closing || !local) continue;

        player_candidates.clear();
        object_candidates.clear();
        for (const auto& candidate : entities.entries()) {
            const auto& entity = candidate.second;
            if (entity.world != local->world) continue;
            auto& candidates = entity.kind == EntityKind::player ? player_candidates : object_candidates;
            candidates.emplace_back(candidate.first, entity.state.position);
        }
        visibility.nearest(observer.entity, local->state.position, player_candidates,
                           max_visible_players, nearest_players, radius_squared);
        visibility.nearest(observer.entity, local->state.position, object_candidates,
                           max_visible_objects, nearest_objects, radius_squared);
        nearest_ids.clear();
        std::merge(nearest_players.begin(), nearest_players.end(), nearest_objects.begin(), nearest_objects.end(),
                   std::back_inserter(nearest_ids));
        nearest.clear();
        for (const auto id : nearest_ids) nearest.emplace_back(id, entities.find(id)->world_generation);
        if (observer.visible == nearest) continue;

        changes.removed.clear();
        changes.added.clear();
        for (const auto& visible : observer.visible) {
            if (!std::binary_search(nearest.begin(), nearest.end(), visible)) changes.removed.push_back(visible.first);
        }
        if (!changes.removed.empty() && !send(observer, wire::Channel::control, wire::pack(changes))) {
            close(observer, Error::transport, false);
            continue;
        }
        changes.removed.clear();

        bool sent = true;
        for (const auto& visible : nearest) {
            if (std::binary_search(observer.visible.begin(), observer.visible.end(), visible)) continue;
            changes.added.push_back(describe(visible.first, *entities.find(visible.first)));
            if (changes.added.size() == wire::spawns_per_packet) {
                sent = send(observer, wire::Channel::control, wire::pack(changes));
                changes.added.clear();
                if (!sent) break;
            }
        }
        if (sent && !changes.added.empty()) sent = send(observer, wire::Channel::control, wire::pack(changes));
        if (sent) {
            observer.visible = nearest;
            observer.visibility_tick = changes.tick;
            observer.confirmed = {};
            observer.pending_baseline = {};
            observer.next_baseline_send = {};
        } else {
            close(observer, Error::transport, false);
        }
    }
}

void ServerSession::Impl::baseline_control(ServerPlayer& player, PacketReader& reader, ServerClock::time_point now)
{
    wire::BaselineControl control;
    if (!wire::unpack(reader, control)) {
        invalid(player);
        return;
    }
    if (control.world_generation != entities.find(player.entity)->world_generation ||
        control.visibility_tick != player.visibility_tick) return;
    if (control.baseline) {
        if (control.baseline != player.pending_baseline.id) return;
        player.confirmed = std::exchange(player.pending_baseline, {});
    } else if (player.confirmed.id) {
        player.confirmed = {};
        player.next_baseline_send = now + std::chrono::seconds(player.recovery_limit.take(now) ? 0 : 1);
        ++metrics.baseline_recoveries;
    }
}

void ServerSession::Impl::send_snapshots(ServerClock::time_point now)
{
    metrics.visible_entities = 0;
    metrics.max_rtt_ms = 0;
    metrics.max_packet_loss = 0;
    for (auto& entry : peers) {
        auto& observer = entry.second;
        const auto* local = entities.find(observer.entity);
        if (observer.closing || !local) continue;

        const auto quality = transport.peer_quality(observer.peer);
        metrics.max_rtt_ms = std::max(metrics.max_rtt_ms, quality.rtt_ms);
        metrics.max_packet_loss = std::max(metrics.max_packet_loss, quality.loss);
        metrics.visible_entities += observer.visible.size();
        if (config.movement_mode == MovementMode::input) {
            send(observer, wire::Channel::state,
                 wire::pack(wire::InputState{local->world_generation, sequence, observer.processed_input,
                                             local->state}));
        }
        if (observer.visible.empty()) continue;

        const auto transmit = [&] {
            const auto packet = wire::pack(snapshot);
            if (!send(observer, wire::Channel::state, packet)) return;
            if (snapshot.delta()) {
                ++metrics.delta_snapshot_packets;
                metrics.delta_snapshot_bytes += packet.bytes().size();
            } else {
                ++metrics.full_snapshot_packets;
                metrics.full_snapshot_bytes += packet.bytes().size();
            }
        };
        snapshot.world_generation = local->world_generation;
        snapshot.visibility_tick = observer.visibility_tick;
        snapshot.tick = sequence;
        snapshot.part = snapshot.parts = 0;
        snapshot.baseline = observer.confirmed.id;
        snapshot.entities.clear();
        for (const auto& [id, generation] : observer.visible) {
            const auto* entity = entities.find(id);
            if (!entity || entity->world_generation != generation || entity->world != local->world) continue;
            wire::Sample sample{id, entity->state};
            if (snapshot.baseline) {
                const auto& samples = observer.confirmed.samples;
                const auto base = std::lower_bound(samples.begin(), samples.end(), id,
                    [](const wire::Sample& value, EntityId target) { return value.id < target; });
                if (base == samples.end() || base->id != id) continue;
                sample.mask = wire::changed_state_fields(base->state, sample.state);
            }
            snapshot.entities.push_back(sample);
            if (snapshot.entities.size() == wire::samples_per_packet) {
                transmit();
                snapshot.entities.clear();
            }
        }
        if (!snapshot.entities.empty()) transmit();

        if (observer.confirmed.id || now < observer.next_baseline_send) continue;
        auto& pending = observer.pending_baseline;
        if (!pending.id) {
            for (const auto& [id, generation] : observer.visible) {
                const auto* entity = entities.find(id);
                if (entity && entity->world_generation == generation && entity->world == local->world) {
                    pending.samples.push_back({id, entity->state});
                }
            }
            if (pending.samples.empty()) continue;
            if (!++observer.next_baseline) ++observer.next_baseline;
            pending.id = observer.next_baseline;
            pending.tick = sequence;
        } else {
            ++metrics.baseline_recoveries;
        }
        observer.next_baseline_send = now + std::chrono::seconds(1);

        snapshot.baseline = pending.id;
        snapshot.tick = pending.tick;
        snapshot.parts = static_cast<std::uint8_t>(
            (pending.samples.size() + wire::samples_per_packet - 1) / wire::samples_per_packet);
        for (snapshot.part = 0; snapshot.part < snapshot.parts; ++snapshot.part) {
            const auto begin = snapshot.part * wire::samples_per_packet;
            const auto end = std::min(begin + wire::samples_per_packet, pending.samples.size());
            snapshot.entities.assign(pending.samples.begin() + begin, pending.samples.begin() + end);
            transmit();
        }
    }
    metrics.peak_visible_entities = std::max(metrics.peak_visible_entities, metrics.visible_entities);
}

}
