#include "hotline_miami_game.hpp"
#include "native_game.hpp"

#include <windows.h>

#include <cstring>
#include <map>
#include <new>

namespace {

struct Adapter {
    const hotline_miami::GameV1& game;
    std::map<uint32_t, void*> avatars;
    bool admitted = false;

    void clear() noexcept
    {
        for (const auto& entry : avatars) game.destroy_remote(entry.second);
        avatars.clear();
    }
};

mp_result MP_CALL start(void** context)
{
    *context = nullptr;
    const auto symbol = GetProcAddress(GetModuleHandleW(nullptr), hotline_miami::query_export);
    hotline_miami::GameQuery query{};
    static_assert(sizeof(query) == sizeof(symbol));
    std::memcpy(&query, &symbol, sizeof(query));
    const auto* game = query ? query(1) : hotline_miami::native_game();
    if (!game || game->size < sizeof(*game) || !game->build ||
        std::strcmp(game->build, hotline_miami::build_id) != 0 ||
        !game->read_local || !game->spawn_remote || !game->update_remote || !game->destroy_remote)
        return MP_INVALID_ARGUMENT;

    *context = new (std::nothrow) Adapter{*game, {}};
    return *context ? MP_OK : MP_OUT_OF_MEMORY;
}

mp_result MP_CALL stop(void* context)
{
    auto* adapter = static_cast<Adapter*>(context);
    adapter->clear();
    delete adapter;
    return MP_OK;
}

void MP_CALL tick(void*, uint32_t) {}

void MP_CALL world_changed(void* context, const mp_adapter_entity*)
{
    auto& adapter = *static_cast<Adapter*>(context);
    adapter.clear();
    adapter.admitted = true;
}

void MP_CALL spawned(void* context, const mp_adapter_entity* entity)
{
    auto& adapter = *static_cast<Adapter*>(context);
    if (!adapter.admitted || entity->kind != MP_ADAPTER_PLAYER) return;
    try {
        const auto [entry, inserted] = adapter.avatars.try_emplace(entity->id, nullptr);
        if (!inserted) return;
        entry->second = adapter.game.spawn_remote(entity);
        if (!entry->second) adapter.avatars.erase(entry);
    } catch (const std::bad_alloc&) {
        // An allocation failure happens before the game creates an avatar.
    }
}

void MP_CALL updated(void* context, uint32_t id, const mp_adapter_state* state)
{
    auto& adapter = *static_cast<Adapter*>(context);
    const auto entry = adapter.avatars.find(id);
    if (entry != adapter.avatars.end()) adapter.game.update_remote(entry->second, state);
}

void MP_CALL despawned(void* context, uint32_t id)
{
    auto& adapter = *static_cast<Adapter*>(context);
    const auto entry = adapter.avatars.find(id);
    if (entry == adapter.avatars.end()) return;
    adapter.game.destroy_remote(entry->second);
    adapter.avatars.erase(entry);
}

void MP_CALL disconnected(void* context)
{
    auto& adapter = *static_cast<Adapter*>(context);
    adapter.clear();
    adapter.admitted = false;
}

uint32_t MP_CALL read_state(void* context, mp_adapter_state* state)
{
    const auto& adapter = *static_cast<Adapter*>(context);
    return adapter.admitted && adapter.game.read_local(state) == 1;
}

const char* const builds[] = {hotline_miami::build_id};
const mp_adapter_v1 api{sizeof(mp_adapter_v1), MP_ADAPTER_STATE, "hotline_miami", "0.1.0", builds, 1,
                       start, stop, tick, world_changed, spawned, updated, despawned, disconnected,
                       read_state, nullptr, nullptr, nullptr};

}

extern "C" MP_ADAPTER_EXPORT mp_result MP_CALL mp_adapter_query(uint32_t version, const mp_adapter_v1** table)
{
    if (!table) return MP_INVALID_ARGUMENT;
    *table = version == MP_ADAPTER_ABI_V1 ? &api : nullptr;
    return *table ? MP_OK : MP_INVALID_ARGUMENT;
}
