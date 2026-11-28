#ifndef MP_SDK_RUNTIME_MEMORY_H
#define MP_SDK_RUNTIME_MEMORY_H

#include "abi.h"
#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Read the entire range from the current process. Use the output only on success. */
MP_API int MP_CALL mp_read_memory(const void* source, void* output, size_t size);

#ifdef __cplusplus
}

#include <cstdint>
#include <type_traits>

namespace mp::memory {
template<class T>
bool read(std::uintptr_t address, T& value) noexcept
{
    static_assert(std::is_trivially_copyable_v<T>);
    return mp_read_memory(reinterpret_cast<const void*>(address), &value, sizeof(value)) != 0;
}
}
#endif

#endif
