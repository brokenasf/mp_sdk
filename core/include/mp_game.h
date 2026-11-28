#ifndef MP_GAME_H
#define MP_GAME_H

#include <stdint.h>

#if defined(_WIN32)
#  if defined(MP_GAME_BUILD)
#    define MP_API __declspec(dllexport)
#  else
#    define MP_API __declspec(dllimport)
#  endif
#  define MP_CALL __cdecl
#else
#  define MP_API __attribute__((visibility("default")))
#  define MP_CALL
#endif

#ifdef __cplusplus
extern "C" {
#endif

#define MP_ABI_VERSION 1u
#define MP_MAX_MESSAGE_BYTES 4096u
#define MP_MAX_PENDING_EVENTS 1024u

typedef struct mp_session mp_session;
typedef uint64_t mp_peer;

typedef int32_t mp_result;
enum {
    MP_OK = 0,
    MP_INVALID_ARGUMENT = 1,
    MP_QUEUE_FULL = 2,
    MP_PEER_UNKNOWN = 3,
    MP_OUT_OF_MEMORY = 4,
    MP_BUSY = 5,
    MP_TRANSPORT_ERROR = 6,
    MP_RUNTIME_ERROR = 7,
    MP_HOOK_CLEANUP_ERROR = 8,
    MP_SIGNATURE_NOT_FOUND = 9,
    MP_SIGNATURE_AMBIGUOUS = 10,
    MP_SIGNATURE_OUT_OF_RANGE = 11,
    MP_WRONG_THREAD = 12
};

typedef uint32_t mp_event;
enum { MP_CONNECTED = 1, MP_MESSAGE = 2, MP_DISCONNECTED = 3 };

typedef struct mp_hooks {
    uint32_t size;
    void* user;
    void (MP_CALL *on_event)(void* user, mp_event event, mp_peer peer,
                            const void* data, uint32_t size);
    void (MP_CALL *on_tick)(void* user, uint32_t elapsed_ms);
    int32_t (MP_CALL *send)(void* user, mp_peer peer,
                            const void* data, uint32_t size);
} mp_hooks;

MP_API uint32_t MP_CALL mp_abi_version(void);
MP_API mp_result MP_CALL mp_create(uint32_t version, const mp_hooks* hooks, mp_session** session);

/* Call on the game thread after the transport has stopped posting. */
MP_API void MP_CALL mp_destroy(mp_session* session);

/* The transport thread posts ordered events. The DLL copies message data. */
MP_API mp_result MP_CALL mp_post(mp_session* session, mp_event event, mp_peer peer,
                                 const void* data, uint32_t size);

/* The first tick binds the game thread. Later ticks and sends must run on it.
 * Hook data is borrowed for the duration of the call. */
MP_API mp_result MP_CALL mp_tick(mp_session* session, uint32_t elapsed_ms);
MP_API mp_result MP_CALL mp_send(mp_session* session, mp_peer peer,
                                 const void* data, uint32_t size);

#ifdef __cplusplus
}
#endif

#endif