#ifndef MP_SDK_RUNTIME_SESSION_H
#define MP_SDK_RUNTIME_SESSION_H

#include "abi.h"
#include "result.h"
#include "session_callbacks.h"

#ifdef __cplusplus
extern "C" {
#endif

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
