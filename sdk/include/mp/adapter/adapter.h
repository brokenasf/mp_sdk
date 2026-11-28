#ifndef MP_SDK_ADAPTER_H
#define MP_SDK_ADAPTER_H

#include "mp/runtime/abi.h"
#include "mp/runtime/result.h"

#ifdef _WIN32
#  define MP_ADAPTER_EXPORT __declspec(dllexport)
#else
#  define MP_ADAPTER_EXPORT __attribute__((visibility("default")))
#endif

#ifdef __cplusplus
extern "C" {
#endif

enum { MP_ADAPTER_ABI_V1 = 1 };
enum { MP_ADAPTER_STATE = 1, MP_ADAPTER_INPUT = 2 };
enum { MP_ADAPTER_PLAYER = 1, MP_ADAPTER_OBJECT = 2 };

typedef struct mp_adapter_state {
    float position[3];
    float rotation[4];
    float velocity[3];
    uint32_t animation;
} mp_adapter_state;

typedef struct mp_adapter_entity {
    uint32_t id;
    uint32_t world;
    uint32_t kind;
    mp_adapter_state state;
    uint32_t player;
    const char* nickname;
    uint32_t nickname_size;
} mp_adapter_entity;

/* All calls are synchronous on the host's owner thread. Callback arguments
 * are borrowed until return. Exceptions must stay within the module. */
typedef struct mp_adapter_v1 {
    uint32_t size;
    uint32_t capabilities;
    const char* game_id;
    const char* version;
    const char* const* supported_builds;
    uint32_t supported_build_count;

    /* Set context as soon as cleanup becomes necessary, even on failure.
     * Successful start must return a context. Failed stop can be retried. */
    mp_result (MP_CALL *start)(void** context);
    mp_result (MP_CALL *stop)(void* context);
    void (MP_CALL *tick)(void* context, uint32_t elapsed_ms);
    void (MP_CALL *world_changed)(void* context, const mp_adapter_entity* local);
    void (MP_CALL *spawned)(void* context, const mp_adapter_entity* remote);
    void (MP_CALL *updated)(void* context, uint32_t id, const mp_adapter_state* state);
    void (MP_CALL *despawned)(void* context, uint32_t id);
    void (MP_CALL *disconnected)(void* context);

    /* Return 1 for a sample, 0 when no sample is ready. */
    uint32_t (MP_CALL *read_state)(void* context, mp_adapter_state* state);
    uint32_t (MP_CALL *read_input)(void* context, uint8_t* bytes, uint32_t capacity, uint32_t* size);
    /* Return 1 if accepted. Simulation also runs during replay and has no side effects. */
    uint32_t (MP_CALL *simulate_input)(const mp_adapter_state* previous, const uint8_t* bytes,
                                      uint32_t size, uint32_t step_ms, mp_adapter_state* next);
    void (MP_CALL *local_state)(void* context, const mp_adapter_state* state, uint32_t processed);
} mp_adapter_v1;

/* Export as "mp_adapter_query". Returned table and metadata live until unload. */
typedef mp_result (MP_CALL *mp_adapter_query_fn)(uint32_t version, const mp_adapter_v1** table);

#ifdef __cplusplus
}
#endif

#endif
