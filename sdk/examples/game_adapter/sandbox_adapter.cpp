#include <mp/adapter/adapter.h>

#ifdef _WIN32
#  define WIN32_LEAN_AND_MEAN
#  ifndef NOMINMAX
#    define NOMINMAX
#  endif
#  include <mp_runtime.h>
#endif

#include "../sandbox/movement.hpp"

#include <algorithm>
#include <cstdio>
#include <map>
#include <new>

namespace {

struct Sandbox {
    std::map<std::uint32_t, mp_adapter_entity> visible;
    std::map<std::uint32_t, std::string> names;
    std::chrono::steady_clock::time_point next_input;
    std::chrono::steady_clock::time_point entered;
    mp_adapter_state initial{};
    std::uint32_t processed{};
    bool rejected{}, settled{};
#ifdef _WIN32
    bool runtime_started{};
#endif
};

mp_result MP_CALL start(void** context)
{
    auto* self = new (std::nothrow) Sandbox;
    *context = self;
    if (!self) return MP_OUT_OF_MEMORY;
#ifdef _WIN32
    const auto image = GetModuleHandleW(nullptr);
    auto* fixture = reinterpret_cast<uint8_t*>(GetProcAddress(image, "mp_sandbox_patch_fixture"));
    if (!fixture) return MP_INVALID_ARGUMENT;
    wchar_t temporary[MAX_PATH]{};
    const auto length = GetTempPathW(MAX_PATH, temporary);
    if (!length || length >= MAX_PATH) return MP_RUNTIME_ERROR;
    self->runtime_started = true;
    const auto result = mp_runtime_initialize(temporary);
    if (result != MP_OK) return result;
    const uint8_t expected = 17, replacement = 23;
    const mp_native_patch patch{fixture, &expected, &replacement, 1};
    return mp_apply_patch_group(1, image, &patch, 1);
#else
    return MP_OK;
#endif
}

mp_result MP_CALL stop(void* context)
{
    auto* self = static_cast<Sandbox*>(context);
#ifdef _WIN32
    if (self->runtime_started) {
        const auto result = mp_runtime_shutdown();
        if (result != MP_OK) return result;
    }
#endif
    delete self;
    return MP_OK;
}

void MP_CALL tick(void*, uint32_t) {}

void MP_CALL world_changed(void* context, const mp_adapter_entity* local)
{
    auto& self = *static_cast<Sandbox*>(context);
    self.entered = std::chrono::steady_clock::now();
    self.initial = local->state;
    self.processed = 0;
    self.next_input = self.entered;
    self.rejected = self.settled = false;
}

void print_animation(const char* name, const mp_adapter_state& state)
{
    std::printf("animation %s %u %g %g\n", name, state.animation, state.position[0], state.velocity[0]);
    std::fflush(stdout);
}

void MP_CALL spawned(void* context, const mp_adapter_entity* entity)
{
    auto& self = *static_cast<Sandbox*>(context);
    // Keep only fields used after the call. The nickname view is borrowed.
    auto copy = *entity;
    copy.nickname = nullptr;
    copy.nickname_size = 0;
    try {
        self.visible.emplace(entity->id, copy);
        if (entity->kind == MP_ADAPTER_PLAYER)
            self.names.emplace(entity->id, std::string(entity->nickname, entity->nickname_size));
    } catch (...) {
        self.visible.erase(entity->id);
        return;
    }
    std::printf("entity spawned %u %s %g\n", entity->id,
                entity->kind == MP_ADAPTER_PLAYER ? "player" : "object", entity->state.position[0]);
    if (entity->kind == MP_ADAPTER_PLAYER) print_animation(self.names.find(entity->id)->second.c_str(), entity->state);
    std::fflush(stdout);
}

void MP_CALL updated(void* context, uint32_t id, const mp_adapter_state* state)
{
    auto& self = *static_cast<Sandbox*>(context);
    const auto entity = self.visible.find(id);
    if (entity == self.visible.end()) return;
    if (entity->second.kind == MP_ADAPTER_PLAYER && entity->second.state.animation != state->animation)
        print_animation(self.names.find(id)->second.c_str(), *state);
    entity->second.state = *state;
}

void MP_CALL despawned(void* context, uint32_t id)
{
    auto& self = *static_cast<Sandbox*>(context);
    self.visible.erase(id);
    self.names.erase(id);
    std::printf("entity despawned %u\n", id);
    std::fflush(stdout);
}

void MP_CALL disconnected(void*) {}

float elapsed(const Sandbox& self)
{
    return std::chrono::duration<float>(std::chrono::steady_clock::now() - self.entered).count();
}

constexpr float move_start = 1.25f;
constexpr float move_duration = 1.0f;
constexpr float speed = 5.0f;

uint32_t MP_CALL read_state(void* context, mp_adapter_state* state)
{
    const auto& self = *static_cast<Sandbox*>(context);
    const auto time = elapsed(self);
    const bool moving = time >= move_start && time < move_start + move_duration;
    *state = self.initial;
    state->position[0] += speed * std::clamp(time - move_start, 0.0f, move_duration);
    state->velocity[0] = moving ? speed : 0.0f;
    state->animation = moving ? 1 : 0;
    return 1;
}

uint32_t MP_CALL read_input(void* context, uint8_t* bytes, uint32_t capacity, uint32_t* size)
{
    auto& self = *static_cast<Sandbox*>(context);
    const auto now = std::chrono::steady_clock::now();
    if (!capacity || now < self.next_input) return 0;
    self.next_input = now + mp::simulation_step;
    const auto time = elapsed(self);
    const bool moving = time >= move_start && time < move_start + move_duration;
    bytes[0] = moving ? 1 : 0;
    if (!self.rejected && self.processed && time >= move_start + move_duration) {
        bytes[0] = 2;
        self.rejected = true;
    }
    *size = 1;
    return 1;
}

uint32_t MP_CALL simulate(const mp_adapter_state* previous, const uint8_t* bytes, uint32_t size,
                          uint32_t step_ms, mp_adapter_state* next)
{
    if (size != 1) return 0;
    mp::EntityState from, to;
    from.position[0] = previous->position[0];
    try {
        if (!sandbox::simulate(from, {{bytes[0]}}, std::chrono::milliseconds(step_ms), to)) return 0;
    } catch (...) {
        return 0;
    }
    *next = *previous;
    next->position[0] = to.position[0];
    next->velocity[0] = to.velocity[0];
    next->animation = to.animation;
    return 1;
}

void MP_CALL local_state(void* context, const mp_adapter_state* state, uint32_t processed)
{
    auto& self = *static_cast<Sandbox*>(context);
    self.processed = processed;
    if (!self.settled && self.rejected && processed > 45 &&
        state->position[0] <= self.initial.position[0] + speed &&
        state->velocity[0] == 0 && state->animation == 0) {
        self.settled = true;
        std::printf("input settled %u %g\n", processed, state->position[0]);
        std::fflush(stdout);
    }
}

const char* const builds[] = {"sandbox"};
const mp_adapter_v1 api{sizeof(mp_adapter_v1), MP_ADAPTER_STATE | MP_ADAPTER_INPUT,
                       "sandbox", "1.0.0", builds, 1, start, stop, tick, world_changed,
                       spawned, updated, despawned, disconnected, read_state, read_input,
                       simulate, local_state};

}

extern "C" MP_ADAPTER_EXPORT mp_result MP_CALL mp_adapter_query(uint32_t version, const mp_adapter_v1** table)
{
    if (!table) return MP_INVALID_ARGUMENT;
    *table = nullptr;
    if (version != MP_ADAPTER_ABI_V1) return MP_INVALID_ARGUMENT;
    *table = &api;
    return MP_OK;
}
