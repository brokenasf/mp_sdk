#include "server_session_impl.hpp"
#include "protocol/message_codec.hpp"

#include <algorithm>
#include <iterator>

namespace mp {

void ServerSession::Impl::update_visibility()
{
    candidates.clear();
    for (const auto& entry : peers) {
        const auto& player = entry.second;
        if (!player.closing && player.state) candidates.emplace_back(player.info.id, *player.state);
    }

    changes.tick = sequence;
    for (auto& entry : peers) {
        auto& observer = entry.second;
        if (observer.closing || !observer.state) continue;

        visibility.nearest(observer.info.id, *observer.state, candidates, nearest);
        if (observer.visible == nearest) continue;

        changes.removed.clear();
        changes.added.clear();
        std::set_difference(observer.visible.begin(), observer.visible.end(), nearest.begin(), nearest.end(),
                            std::back_inserter(changes.removed));
        if (!changes.removed.empty() && !send(observer, wire::Channel::control, wire::pack(changes))) {
            close(observer, Error::transport, false);
            continue;
        }
        changes.removed.clear();

        bool sent = true;
        for (const auto id : nearest) {
            if (std::binary_search(observer.visible.begin(), observer.visible.end(), id)) continue;
            if (const auto* player = find(id)) changes.added.push_back(player->info);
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
        if (observer.closing || observer.visible.empty()) continue;
        snapshot.players.clear();
        for (const auto id : observer.visible) {
            const auto* player = find(id);
            if (!player || !player->state) continue;
            snapshot.players.push_back({id, *player->state});
            if (snapshot.players.size() == wire::samples_per_packet) {
                send(observer, wire::Channel::state, wire::pack(snapshot));
                snapshot.players.clear();
            }
        }
        if (!snapshot.players.empty()) send(observer, wire::Channel::state, wire::pack(snapshot));
    }
}

}
