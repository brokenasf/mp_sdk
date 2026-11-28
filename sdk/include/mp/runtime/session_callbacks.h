#ifndef MP_SDK_RUNTIME_SESSION_CALLBACKS_H
#define MP_SDK_RUNTIME_SESSION_CALLBACKS_H

#include "abi.h"
#include "event.h"
#include "session_types.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct mp_hooks {
    uint32_t size;
    void* user;
    void (MP_CALL *on_event)(void* user, mp_event event, mp_peer peer,
                            const void* data, uint32_t size);
    void (MP_CALL *on_tick)(void* user, uint32_t elapsed_ms);
    int32_t (MP_CALL *send)(void* user, mp_peer peer,
                            const void* data, uint32_t size);
} mp_hooks;

#ifdef __cplusplus
}
#endif

#endif
