#include "hotline_miami_game.hpp"
#include "../src/entry/player_pose.hpp"

#include <windows.h>

#include <cstdio>
#include <cstring>

namespace {

int avatar;
int spawns, updates, destroys;
bool live, wrong_handle, can_spawn = true, can_read = true;

uint32_t MP_CALL read_local(mp_adapter_state* state) noexcept
{
    if (!can_read) return 0;
    *state = {};
    state->position[0] = 4;
    state->rotation[3] = 1;
    return 1;
}

void* MP_CALL spawn_remote(const mp_adapter_entity*) noexcept
{
    ++spawns;
    if (!can_spawn) return nullptr;
    live = true;
    return &avatar;
}

void MP_CALL update_remote(void* handle, const mp_adapter_state* state) noexcept
{
    wrong_handle |= handle != &avatar || !live;
    avatar = static_cast<int>(state->position[0]);
    ++updates;
}

void MP_CALL destroy_remote(void* handle) noexcept
{
    wrong_handle |= handle != &avatar || !live;
    live = false;
    ++destroys;
}

hotline_miami::GameV1 game{sizeof(game), "unknown", read_local, spawn_remote, update_remote, destroy_remote};

#define REQUIRE(condition) do { \
    if (!(condition)) { std::fprintf(stderr, "Failed at line %d: %s\n", __LINE__, #condition); return false; } \
} while (false)

bool check_pose()
{
    using namespace hotline_miami;
    mp_adapter_state state{};
    REQUIRE(!has_pose(state));
    state.animation = pose_ready;
    REQUIRE(has_pose(state));
    int sprite{}, image{};
    REQUIRE(!decode_animation(state.animation, sprite, image));
    state.animation = encode_animation(0, 37);
    REQUIRE(has_pose(state) && decode_animation(state.animation, sprite, image) && sprite == 0 && image == 37);
    REQUIRE(!decode_animation(encode_animation(-1, 3), sprite, image));
    REQUIRE(!decode_animation(encode_animation(archive_sprite_limit, 3), sprite, image));
    REQUIRE(!decode_animation(encode_animation(2, image_mask + 1), sprite, image));
    REQUIRE(!decode_animation(1, sprite, image));

    // Soft approach, stop at the body, allow shared-spawn escape, and ignore a reset-sized jump.
    REQUIRE(std::abs(contact_progress({0, 0}, {8, 0}, {20, 0}) - 0.7) < 1e-9);
    REQUIRE(std::abs(contact_progress({0, 0}, {20, 0}, {20, 0}) - 0.5) < 1e-9);
    REQUIRE(contact_progress({0, 0}, {6, 0}, {0, 0}) == 1);
    REQUIRE(contact_progress({0, 0}, {4, 0}, {2, 0}) == 0);
    REQUIRE(contact_progress({4, 0}, {6, 0}, {2, 0}) == 1);
    REQUIRE(contact_progress({0, 0}, {80, 0}, {20, 0}) == 1);
    REQUIRE(contact_progress({0, 0}, {20, 0}, {10, 17}) == 1);
    return true;
}

bool check(HMODULE library)
{
    const auto symbol = GetProcAddress(library, "mp_adapter_query");
    REQUIRE(symbol);
    mp_adapter_query_fn query{};
    static_assert(sizeof(query) == sizeof(symbol));
    std::memcpy(&query, &symbol, sizeof(query));
    const mp_adapter_v1* api = nullptr;
    REQUIRE(query(2, &api) == MP_INVALID_ARGUMENT && !api);
    REQUIRE(query(MP_ADAPTER_ABI_V1, &api) == MP_OK && api);
    REQUIRE(api->capabilities == MP_ADAPTER_STATE);
    void* context = nullptr;
    REQUIRE(api->start(&context) == MP_INVALID_ARGUMENT && !context);
    game.build = hotline_miami::build_id;
    REQUIRE(api->start(&context) == MP_OK && context);
    mp_adapter_entity entity{};
    entity.id = 12;
    entity.kind = MP_ADAPTER_PLAYER;
    entity.state.position[0] = 9;
    mp_adapter_state local{};
    api->spawned(context, &entity);
    REQUIRE(spawns == 0 && api->read_state(context, &local) == 0);

    api->world_changed(context, &entity);
    can_read = false;
    REQUIRE(api->read_state(context, &local) == 0);
    can_read = true;
    REQUIRE(api->read_state(context, &local) == 1 && local.position[0] == 4);
    entity.kind = MP_ADAPTER_OBJECT;
    api->spawned(context, &entity);
    REQUIRE(spawns == 0);
    entity.kind = MP_ADAPTER_PLAYER;
    can_spawn = false;
    api->spawned(context, &entity);
    api->updated(context, entity.id, &entity.state);
    REQUIRE(spawns == 1 && !live && updates == 0);
    can_spawn = true;
    api->spawned(context, &entity);
    api->spawned(context, &entity);
    api->updated(context, entity.id + 1, &entity.state);
    api->updated(context, entity.id, &entity.state);
    REQUIRE(spawns == 2 && updates == 1 && avatar == 9);
    api->despawned(context, entity.id);
    api->despawned(context, entity.id);
    REQUIRE(destroys == 1 && !live);

    api->spawned(context, &entity);
    api->world_changed(context, &entity);
    REQUIRE(destroys == 2 && !live);
    api->spawned(context, &entity);
    api->disconnected(context);
    REQUIRE(destroys == 3 && !live && api->read_state(context, &local) == 0);
    api->world_changed(context, &entity);
    api->spawned(context, &entity);
    REQUIRE(api->stop(context) == MP_OK);
    REQUIRE(spawns == 5 && destroys == 4 && !live && !wrong_handle);
    return true;
}

}

extern "C" __declspec(dllexport)
const hotline_miami::GameV1* MP_CALL mp_hotline_miami_game_query(uint32_t version) noexcept
{
    return version == 1 ? &game : nullptr;
}

int wmain(int argc, wchar_t** argv)
{
    if (argc != 2) return 2;
    const auto library = LoadLibraryW(argv[1]);
    if (!library) {
        std::fprintf(stderr, "LoadLibraryW failed: %lu\n", GetLastError());
        return 1;
    }
    const bool passed = check_pose() && check(library);
    FreeLibrary(library);
    return passed ? 0 : 1;
}
