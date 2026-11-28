#pragma once

#include <mp/adapter/adapter.h>

namespace hotline_miami {

inline constexpr char build_id[] = "807902";
inline constexpr char query_export[] = "mp_hotline_miami_game_query";

// The game host verifies the installed build before exposing this table.
// The table must outlive the adapter. Callbacks run on the game thread.
struct GameV1 {
    uint32_t size;
    const char* build;
    uint32_t (MP_CALL *read_local)(mp_adapter_state*) noexcept;
    // A null handle means no avatar was created. Arguments are borrowed.
    void* (MP_CALL *spawn_remote)(const mp_adapter_entity*) noexcept;
    void (MP_CALL *update_remote)(void*, const mp_adapter_state*) noexcept;
    void (MP_CALL *destroy_remote)(void*) noexcept;
};

using GameQuery = const GameV1* (MP_CALL*)(uint32_t version) noexcept;

}
