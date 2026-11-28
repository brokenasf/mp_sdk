#include <mp/adapter/adapter.h>

#ifndef MP_TEST_ADAPTER_CASE
#define MP_TEST_ADAPTER_CASE 0
#endif

#if MP_TEST_ADAPTER_CASE == 1

MP_ADAPTER_EXPORT int MP_CALL unrelated_export(void) { return 1; }

#else

static int active;
static int stop_attempts;
static uint32_t world;
static unsigned remote_count;
static int local_present;
static mp_adapter_state local;

static mp_result MP_CALL start(void** context)
{
    if (active) return MP_BUSY;
    active = 1;
    stop_attempts = 0;
    world = 0;
    remote_count = 0;
    local_present = 0;
    *context = &active;
    return MP_TEST_ADAPTER_CASE == 5 ? MP_RUNTIME_ERROR : MP_OK;
}

static mp_result MP_CALL stop(void* context)
{
    if (context != &active || !active || local_present || remote_count) return MP_INVALID_ARGUMENT;
    if (MP_TEST_ADAPTER_CASE == 5 && stop_attempts++ == 0) return MP_BUSY;
    active = 0;
    return MP_OK;
}

static void MP_CALL tick(void* context, uint32_t elapsed) { (void)context; (void)elapsed; }
static void MP_CALL world_changed(void* context, const mp_adapter_entity* value)
{
    (void)context;
    world = value->world;
    local = value->state;
    local_present = 1;
}
static void MP_CALL spawned(void* context, const mp_adapter_entity* value)
{
    (void)context; (void)value;
    ++remote_count;
}
static void MP_CALL updated(void* context, uint32_t id, const mp_adapter_state* state)
{
    (void)context; (void)id; (void)state;
}
static void MP_CALL despawned(void* context, uint32_t id)
{
    (void)context; (void)id;
    --remote_count;
}
static void MP_CALL disconnected(void* context)
{
    (void)context;
    local_present = 0;
}
static uint32_t MP_CALL read_state(void* context, mp_adapter_state* state)
{
    (void)context;
    if (!local_present || !world || !remote_count) return 0;
    *state = local;
    state->position[0] += 0.25f;
    return 1;
}

static const char* const builds[] = {"fixture"};
static const mp_adapter_v1 api = {
    MP_TEST_ADAPTER_CASE == 3 ? sizeof(uint32_t) : sizeof(mp_adapter_v1),
    MP_TEST_ADAPTER_CASE == 4 ? MP_ADAPTER_STATE | MP_ADAPTER_INPUT : MP_ADAPTER_STATE,
    "test", "1.0.0", builds, 1, start, stop, tick, world_changed, spawned, updated, despawned, disconnected,
    read_state, 0, 0, 0
};

MP_ADAPTER_EXPORT mp_result MP_CALL mp_adapter_query(uint32_t version, const mp_adapter_v1** table)
{
    *table = 0;
    if (version != MP_ADAPTER_ABI_V1 || MP_TEST_ADAPTER_CASE == 2) return MP_INVALID_ARGUMENT;
    *table = &api;
    return MP_OK;
}

#endif
