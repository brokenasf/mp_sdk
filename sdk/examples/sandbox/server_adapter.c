#include <mp/adapter/server_adapter.h>

#include <limits.h>

static mp_result MP_CALL describe(void* context, const mp_lua_value* args, uint32_t count,
                                  void* writer, mp_lua_results_fn write)
{
    const char label[] = "sandbox adapter";
    const mp_lua_text text = {label, sizeof(label) - 1};
    mp_lua_value result[2] = {{0}};
    (void)context;
    if (count != 1 || args[0].type != MP_LUA_INTEGER || args[0].as.integer == INT64_MAX)
        return MP_INVALID_ARGUMENT;
    result[0].type = MP_LUA_STRING;
    result[0].as.string = text;
    result[1].type = MP_LUA_INTEGER;
    result[1].as.integer = args[0].as.integer + 1;
    return write(writer, result, 2);
}

static mp_result MP_CALL start(const mp_server_adapter_host_v1* host, void** context)
{
    const mp_lua_text capability = {"sandbox_world", 13};
    const mp_lua_text function = {"describe", 8};
    mp_result result;
    *context = 0;
    if (host->size < sizeof(*host)) return MP_INVALID_ARGUMENT;
    result = host->add_capability(host->context, capability);
    if (result != MP_OK) return result;
    return host->add_function(host->context, function, describe);
}

static void MP_CALL stop(void* context)
{
    (void)context;
}

static const mp_server_adapter_v1 api = {
    sizeof(mp_server_adapter_v1), {"sandbox", 7}, start, stop
};

MP_ADAPTER_EXPORT mp_result MP_CALL mp_server_adapter_query(uint32_t version,
                                                           const mp_server_adapter_v1** result)
{
    if (!result || version != MP_SERVER_ADAPTER_ABI_V1) return MP_INVALID_ARGUMENT;
    *result = &api;
    return MP_OK;
}
