#ifndef MP_SDK_RUNTIME_LIFECYCLE_H
#define MP_SDK_RUNTIME_LIFECYCLE_H

#include "abi.h"
#include "result.h"
#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Lifecycle and native hook changes are serialized by the game. */
MP_API mp_result MP_CALL mp_runtime_initialize(const wchar_t* log_directory);
MP_API mp_result MP_CALL mp_runtime_shutdown(void);
MP_API void MP_CALL mp_log(const char* message);

#ifdef __cplusplus
}
#endif

#endif
