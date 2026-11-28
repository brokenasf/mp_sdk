#include "memory/windows/mapped_image.hpp"

#include <mp/runtime/memory.h>

namespace {
bool matches(uintptr_t base, const mp_mapped_image_key& key)
{
    IMAGE_DOS_HEADER dos{};
    if (!mp_read_memory(reinterpret_cast<const void*>(base), &dos, sizeof(dos)) ||
        dos.e_magic != IMAGE_DOS_SIGNATURE || dos.e_lfanew < static_cast<LONG>(sizeof(dos)) ||
        dos.e_lfanew > 0x1000) return false;

    IMAGE_NT_HEADERS nt{};
    return mp_read_memory(reinterpret_cast<const void*>(base + dos.e_lfanew), &nt, sizeof(nt)) &&
           nt.Signature == IMAGE_NT_SIGNATURE && nt.FileHeader.Machine == key.machine &&
           nt.FileHeader.TimeDateStamp == key.timestamp && nt.OptionalHeader.Magic == IMAGE_NT_OPTIONAL_HDR_MAGIC &&
           nt.OptionalHeader.SizeOfImage == key.size_of_image && nt.OptionalHeader.AddressOfEntryPoint == key.entry_rva;
}
}

int MP_CALL mp_read_memory(const void* source, void* output, size_t size)
{
    if (!source || !output || !size) return 0;
    SIZE_T read{};
    return ReadProcessMemory(GetCurrentProcess(), source, output, size, &read) && read == size;
}

HMODULE mp::windows::find_mapped_image(const mp_mapped_image_key& key)
{
    MEMORY_BASIC_INFORMATION region{};
    for (uintptr_t cursor = 0; VirtualQuery(reinterpret_cast<const void*>(cursor), &region, sizeof(region));) {
        const auto base = reinterpret_cast<uintptr_t>(region.BaseAddress);
        if (region.State == MEM_COMMIT && region.AllocationBase == region.BaseAddress &&
            !(region.Protect & (PAGE_GUARD | PAGE_NOACCESS)) && matches(base, key))
            return reinterpret_cast<HMODULE>(base);
        const auto next = base + region.RegionSize;
        if (next <= cursor) break;
        cursor = next;
    }
    return nullptr;
}
