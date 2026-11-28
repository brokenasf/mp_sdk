#include "server_session_impl.hpp"
#include "protocol/message_codec.hpp"

#include <algorithm>
#include <iterator>

namespace mp {

void ServerSession::Impl::update_visibility()
{
    changes.tick = sequence;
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
                           max_visible_players, nearest_players);
        visibility.nearest(observer.entity, local->state.position, object_candidates,
                           max_visible_objects, nearest_objects);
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
        } else {
            close(observer, Error::transport, false);
        }
    }
}

void ServerSession::Impl::send_snapshots()
{
    snapshot.tick = sequence;
    for (auto& entry : peers) {
        auto& observer = entry.second;
        const auto* local = entities.find(observer.entity);
        if (observer.closing || !local || observer.visible.empty()) continue;
        snapshot.world_generation = local->world_generation;
        snapshot.entities.clear();
        for (const auto& [id, generation] : observer.visible) {
            const auto* entity = entities.find(id);
            if (!entity || entity->world_generation != generation || entity->world != local->world) continue;
            snapshot.entities.push_back({id, entity->state});
            if (snapshot.entities.size() == wire::samples_per_packet) {
                const auto sent = send(observer, wire::Channel::state, wire::pack(snapshot));
                snapshot.entities.clear();
                if (!sent) break;
            }
        }
        if (!snapshot.entities.empty()) send(observer, wire::Channel::state, wire::pack(snapshot));
    }
}

}
