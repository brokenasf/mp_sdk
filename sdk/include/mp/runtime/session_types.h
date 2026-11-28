#ifndef MP_SDK_RUNTIME_SESSION_TYPES_H
#define MP_SDK_RUNTIME_SESSION_TYPES_H

#include <stdint.h>

#define MP_ABI_VERSION 1u
#define MP_MAX_MESSAGE_BYTES 4096u
#define MP_MAX_PENDING_EVENTS 1024u

typedef struct mp_session mp_session;
typedef uint64_t mp_peer;

#endif
