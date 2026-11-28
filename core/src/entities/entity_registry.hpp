#pragma once

#include <mp/shared/types/entity.hpp>

#include <unordered_map>

namespace mp {

class EntityRegistry {
public:
    EntityId create(WorldId world, EntityKind kind, const EntityState& state, PlayerId owner)
    {
        if (!next_) return 0;
        const auto id = next_++;
        entries_.emplace(id, Entry{world, kind, state, owner});
        return id;
    }

    struct Entry {
        WorldId world;
        EntityKind kind;
        EntityState state;
        PlayerId owner;
        std::uint32_t world_generation{};
    };

    const Entry* find(EntityId id) const
    {
        const auto found = entries_.find(id);
        return found == entries_.end() ? nullptr : &found->second;
    }

    Entry* find(EntityId id)
    {
        const auto found = entries_.find(id);
        return found == entries_.end() ? nullptr : &found->second;
    }

    void erase(EntityId id) { entries_.erase(id); }
    void erase_owned(PlayerId owner, EntityId keep = 0)
    {
        for (auto it = entries_.begin(); it != entries_.end();) {
            if (it->second.owner == owner && it->first != keep) it = entries_.erase(it);
            else ++it;
        }
    }

    void clear() { entries_.clear(); }
    const auto& entries() const noexcept { return entries_; }

private:
    std::unordered_map<EntityId, Entry> entries_;
    EntityId next_ = 1;
};

}
