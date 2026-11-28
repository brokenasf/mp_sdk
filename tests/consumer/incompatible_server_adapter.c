#include <mp/adapter/server_adapter.h>

#include <stdlib.h>

static mp_result MP_CALL start(const mp_server_adapter_host_v1* host, void** context)
{
    (void)host;
    (void)context;
    abort();
}

static void MP_CALL stop(void* context)
{
    (void)context;
    abort();
}

static const mp_server_adapter_v1 incomplete = {
    sizeof(uint32_t), {"test", 4}, start, stop
};

MP_ADAPTER_EXPORT mp_result MP_CALL mp_server_adapter_query(uint32_t version,
                                                           const mp_server_adapter_v1** table)
{
    if (!table || version != MP_SERVER_ADAPTER_ABI_V1) return MP_INVALID_ARGUMENT;
    *table = &incomplete;
    return MP_OK;
}
