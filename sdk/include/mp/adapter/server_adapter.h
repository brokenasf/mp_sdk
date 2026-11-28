#ifndef MP_SDK_SERVER_ADAPTER_H
#define MP_SDK_SERVER_ADAPTER_H

#include "mp/adapter/adapter.h"

#ifdef __cplusplus
extern "C" {
#endif

enum { MP_SERVER_ADAPTER_ABI_V1 = 1 };
enum { MP_LUA_MAX_VALUES = 16, MP_LUA_MAX_STRING_BYTES = 4096 };
enum { MP_LUA_NIL, MP_LUA_BOOLEAN, MP_LUA_INTEGER, MP_LUA_NUMBER, MP_LUA_STRING };

typedef struct mp_lua_text {
    const char* data;
    uint32_t size;
} mp_lua_text;

typedef struct mp_lua_value {
    uint32_t type;
    union {
        uint32_t boolean;
        int64_t integer;
        double number;
        mp_lua_text string;
    } as;
} mp_lua_value;

/* The host copies results during the call. Arguments and result writer are
 * valid only during the adapter function call, on the server owner thread. */
typedef mp_result (MP_CALL *mp_lua_results_fn)(void*, const mp_lua_value*, uint32_t);
typedef mp_result (MP_CALL *mp_lua_function_fn)(void*, const mp_lua_value*, uint32_t,
                                                void*, mp_lua_results_fn);

typedef struct mp_server_adapter_host_v1 {
    uint32_t size;
    void* context;
    mp_result (MP_CALL *add_function)(void*, mp_lua_text, mp_lua_function_fn);
    mp_result (MP_CALL *add_capability)(void*, mp_lua_text);
} mp_server_adapter_host_v1;

typedef struct mp_server_adapter_v1 {
    uint32_t size;
    mp_lua_text id;
    /* The registrar is borrowed for start. Set context before any work
     * requiring stop, including when returning a startup error. */
    mp_result (MP_CALL *start)(const mp_server_adapter_host_v1*, void** context);
    void (MP_CALL *stop)(void* context);
} mp_server_adapter_v1;

/* Export as "mp_server_adapter_query". The returned table lives until
 * unload. No exceptions may cross this C ABI. */
typedef mp_result (MP_CALL *mp_server_adapter_query_fn)(uint32_t, const mp_server_adapter_v1**);

#ifdef __cplusplus
}
#endif

#endif
