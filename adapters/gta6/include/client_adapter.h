#ifndef MP_GTA6_CLIENT_ADAPTER_H
#define MP_GTA6_CLIENT_ADAPTER_H

#include <mp/adapter/adapter.h>
#include <stddef.h>

enum { GTA6_CLIENT_ABI_V1 = 1 };
enum { GTA6_GAME_FAILED = -1, GTA6_GAME_PENDING = 0, GTA6_GAME_READY = 1 };

typedef uint64_t gta6_handle;

typedef struct gta6_seat_input {
    gta6_handle vehicle;
    uint8_t seat;
    uint8_t enter;
} gta6_seat_input;

/* The bridge and adapter run on the same guest game thread. A pending
 * operation may be retried with newer state. remove_remote receives a zero
 * handle when it must cancel a pending spawn by network entity ID. */
typedef struct gta6_game_v1 {
    uint32_t size;
    void* context;
    int (MP_CALL *prepare_world)(void*);
    int (MP_CALL *suppress_population)(void*);
    gta6_handle (MP_CALL *local_player)(void*);
    int (MP_CALL *spawn_player)(void*, uint32_t, const mp_adapter_state*, gta6_handle*);
    int (MP_CALL *spawn_vehicle)(void*, uint32_t, uint64_t, const mp_adapter_state*, gta6_handle*);
    void (MP_CALL *remove_remote)(void*, uint32_t, gta6_handle);
    int (MP_CALL *read_state)(void*, gta6_handle, mp_adapter_state*);
    /* Also receives the local handle for a server teleport/world reset.
     * Copy state before returning if application is deferred; read_state
     * on that local handle stays pending until the authoritative reset lands. */
    void (MP_CALL *apply_state)(void*, gta6_handle, const mp_adapter_state*);
    /* A zero vehicle detaches the player. animate is zero for late snapshots. */
    int (MP_CALL *set_seat)(void*, gta6_handle player, gta6_handle vehicle, uint8_t seat, int animate);
    void (MP_CALL *set_vehicle_authority)(void*, gta6_handle, int);
    /* Report the game's controller action before playing the local transition. */
    int (MP_CALL *poll_seat_input)(void*, gta6_seat_input*);
    void (MP_CALL *seat_denied)(void*);
    uint32_t (MP_CALL *poll_chat)(void*, char*, uint32_t);
    void (MP_CALL *show_chat)(void*, const char*, uint32_t, const char*, uint32_t);
    void (MP_CALL *release_world)(void*);
} gta6_game_v1;

typedef struct gta6_client_options {
    const char* address;
    uint16_t port;
    const char* nickname;
    const wchar_t* cache_path;
    const wchar_t* log_path;
} gta6_client_options;

/* tick returns READY after world preparation and handshake, PENDING while
 * opening the world or connecting, and FAILED on a fatal error. */
typedef struct gta6_client_v1 {
    uint32_t size;
    mp_result (MP_CALL *start)(const gta6_game_v1*, const gta6_client_options*, void**);
    int (MP_CALL *tick)(void*);
    void (MP_CALL *stop)(void*);
} gta6_client_v1;

#ifdef __cplusplus
extern "C" {
#endif

typedef mp_result (MP_CALL *gta6_client_query_fn)(uint32_t, const gta6_client_v1**);
typedef int (MP_CALL *gta6_launcher_tick_fn)(const gta6_game_v1*, const wchar_t*, const wchar_t*);
typedef void (MP_CALL *gta6_launcher_stop_fn)(void);

#ifdef __cplusplus
}
#endif

#endif
