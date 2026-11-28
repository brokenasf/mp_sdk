#include "mp/runtime/patch.h"
#include "memory/windows/patch.hpp"

#include <algorithm>
#include <cstring>
#include <limits>
#include <map>
#include <vector>

namespace {

struct PatchSpan {
    uintptr_t address;
    std::vector<uint8_t> original;
    std::vector<uint8_t> replacement;
    bool executable;
    bool changed = false;
    bool flush_pending = false;
    bool protection_pending = false;
    DWORD protection = 0;
};

using PatchGroup = std::vector<PatchSpan>;
std::map<uint64_t, PatchGroup> groups;
bool accepting = false;
#ifdef MP_PATCH_TESTING
unsigned writes_before_failure = (std::numeric_limits<unsigned>::max)();
#endif

bool overlaps(uintptr_t first, uintptr_t end, const PatchGroup& group)
{
    return std::any_of(group.begin(), group.end(), [&](const PatchSpan& span) {
        return first < span.address + span.original.size() && span.address < end;
    });
}

bool finish_write(PatchSpan& span)
{
    auto* address = reinterpret_cast<void*>(span.address);
    const auto size = span.original.size();
    if (span.flush_pending && FlushInstructionCache(GetCurrentProcess(), address, size))
        span.flush_pending = false;
    DWORD unused{};
    if (span.protection_pending && VirtualProtect(address, size, span.protection, &unused))
        span.protection_pending = false;
    return !span.flush_pending && !span.protection_pending;
}

bool write_patch(PatchSpan& span, bool apply)
{
#ifdef MP_PATCH_TESTING
    if (apply && writes_before_failure-- == 0) return false;
#endif
    auto* address = reinterpret_cast<void*>(span.address);
    const auto& data = apply ? span.replacement : span.original;
    if (!span.protection_pending) {
        const DWORD writable = span.executable ? PAGE_EXECUTE_READWRITE : PAGE_READWRITE;
        if (!VirtualProtect(address, data.size(), writable, &span.protection)) return false;
        span.protection_pending = true;
    }
    std::memcpy(address, data.data(), data.size());
    span.changed = apply;
    span.flush_pending = span.executable;
    return finish_write(span);
}

bool restore(PatchGroup& group)
{
    bool ok = true;
    // Stop if a later span still needs its page protection restored. An
    // earlier span on the same page must observe the original protection.
    for (auto it = group.rbegin(); it != group.rend(); ++it) {
        if (it->changed ? !write_patch(*it, false) : !finish_write(*it)) {
            ok = false;
            if (it->protection_pending) break;
        }
    }
    return ok;
}

mp_result prepare(HMODULE image, const mp_native_patch* patches, uint32_t count, PatchGroup& pending)
{
    for (uint32_t i = 0; i < count; ++i) {
        const auto& patch = patches[i];
        auto first = reinterpret_cast<uintptr_t>(patch.address);
        if (!first || !patch.size || !patch.expected || !patch.replacement ||
            patch.size > (std::numeric_limits<uintptr_t>::max)() - first) return MP_INVALID_ARGUMENT;

        const auto end = first + patch.size;
        if (overlaps(first, end, pending)) return MP_INVALID_ARGUMENT;
        for (const auto& group : groups)
            if (overlaps(first, end, group.second)) return MP_INVALID_ARGUMENT;

        while (first != end) {
            MEMORY_BASIC_INFORMATION region{};
            const auto* bytes = reinterpret_cast<const uint8_t*>(first);
            if (!VirtualQuery(bytes, &region, sizeof(region)) || region.AllocationBase != image ||
                region.State != MEM_COMMIT || region.Type != MEM_IMAGE || (region.Protect & PAGE_GUARD))
                return MP_INVALID_ARGUMENT;
            const auto protection = region.Protect & 0xff;
            const bool executable = protection == PAGE_EXECUTE_READ || protection == PAGE_EXECUTE_READWRITE ||
                                    protection == PAGE_EXECUTE_WRITECOPY;
            if (!executable && protection != PAGE_READONLY && protection != PAGE_READWRITE &&
                protection != PAGE_WRITECOPY) return MP_INVALID_ARGUMENT;

            const auto offset = first - reinterpret_cast<uintptr_t>(region.BaseAddress);
            const auto size = (std::min)(end - first, static_cast<uintptr_t>(region.RegionSize) - offset);
            const auto index = patch.size - (end - first);
            if (!size || std::memcmp(bytes, patch.expected + index, size) != 0)
                return MP_PATCH_MISMATCH;
            pending.push_back({first, {bytes, bytes + size},
                               {patch.replacement + index, patch.replacement + index + size}, executable});
            first += size;
        }
    }
    return MP_OK;
}

}

namespace mp::windows {

void start_patches() { accepting = true; }

#ifdef MP_PATCH_TESTING
void fail_patch_after(unsigned successful_writes) { writes_before_failure = successful_writes; }
#endif

bool stop_patches()
{
    accepting = false;
    while (!groups.empty()) {
        const auto pending = std::find_if(groups.begin(), groups.end(), [](const auto& group) {
            return std::any_of(group.second.begin(), group.second.end(), [](const PatchSpan& span) {
                return span.protection_pending;
            });
        });
        const auto id = pending != groups.end() ? pending->first : groups.rbegin()->first;
        if (mp_remove_patch_group(id) != MP_OK) return false;
    }
    return true;
}

}

mp_result MP_CALL mp_apply_patch_group(uint64_t group, HMODULE image,
                                       const mp_native_patch* patches, uint32_t count)
{
    if (!accepting) return MP_RUNTIME_ERROR;
    if (!image || !patches || !count || groups.count(group)) return MP_INVALID_ARGUMENT;
    // A prior failed rollback may still own writable protection on a shared page.
    for (const auto& installed : groups)
        for (const auto& span : installed.second)
            if (span.protection_pending || span.flush_pending) return MP_PATCH_CLEANUP_ERROR;
    PatchGroup pending;
    try {
        const auto result = prepare(image, patches, count, pending);
        if (result != MP_OK) return result;
        const auto installed = groups.emplace(group, std::move(pending)).first;
        for (auto& span : installed->second) {
            if (write_patch(span, true)) continue;
            if (mp_remove_patch_group(group) != MP_OK) return MP_PATCH_CLEANUP_ERROR;
            return MP_RUNTIME_ERROR;
        }
    } catch (...) {
        // All allocations precede the first write.
        return MP_OUT_OF_MEMORY;
    }
    return MP_OK;
}

mp_result MP_CALL mp_remove_patch_group(uint64_t group)
{
    const auto found = groups.find(group);
    if (found == groups.end()) return MP_OK;
    for (const auto& installed : groups) {
        if (installed.first == group) continue;
        for (const auto& span : installed.second)
            if (span.protection_pending) return MP_PATCH_CLEANUP_ERROR;
    }
    if (!restore(found->second)) return MP_PATCH_CLEANUP_ERROR;
    groups.erase(found);
    return MP_OK;
}
