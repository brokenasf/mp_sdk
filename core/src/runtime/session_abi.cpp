#include "mp_session.hpp"

#include <memory>
#include <new>

uint32_t MP_CALL mp_abi_version()
{
    return MP_ABI_VERSION;
}

mp_result MP_CALL mp_create(uint32_t version, const mp_hooks* hooks, mp_session** session)
{
    if (!session) return MP_INVALID_ARGUMENT;
    *session = nullptr;
    if (version != MP_ABI_VERSION || !hooks || hooks->size != sizeof(mp_hooks) ||
        !hooks->on_event || !hooks->send) return MP_INVALID_ARGUMENT;

    try {
        *session = std::make_unique<mp_session>(*hooks).release();
        return MP_OK;
    } catch (const std::bad_alloc&) {
        return MP_OUT_OF_MEMORY;
    }
}

void MP_CALL mp_destroy(mp_session* session)
{
    delete session; // The C ABI takes back ownership from the caller.
}

mp_result MP_CALL mp_post(mp_session* session, mp_event event, mp_peer peer,
                          const void* data, uint32_t size)
{
    return session ? session->post(event, peer, data, size) : MP_INVALID_ARGUMENT;
}

mp_result MP_CALL mp_tick(mp_session* session, uint32_t elapsed_ms)
{
    return session ? session->tick(elapsed_ms) : MP_INVALID_ARGUMENT;
}

mp_result MP_CALL mp_send(mp_session* session, mp_peer peer, const void* data, uint32_t size)
{
    return session ? session->send(peer, data, size) : MP_INVALID_ARGUMENT;
}
