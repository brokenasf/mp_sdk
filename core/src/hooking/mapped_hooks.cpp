#include "mp_runtime.h"
#include "hooking/hooking.hpp"
#include "memory/windows/mapped_image.hpp"

#include <cstdio>
#include <map>
#include <new>

namespace {
struct mapped_hooks {
    uint64_t group;
    mp_mapped_image_key key;
    const mp_signature_hook* hooks;
    uint32_t count;
    HMODULE* image;
    HMODULE owner{};
    HANDLE cancel{};
    HANDLE worker{};
    mp_result installation{MP_SIGNATURE_NOT_FOUND};
    bool stopped{};
};

// Lifecycle access is serialized by the caller. The worker owns the result
// until it has joined, and hook mutations are serialized in hooking.cpp.
std::map<uint64_t, mapped_hooks> groups;

DWORD WINAPI install(void* context)
{
    auto& entry = *static_cast<mapped_hooks*>(context);
    for (unsigned attempt = 0; attempt < 240; ++attempt) {
        if (WaitForSingleObject(entry.cancel, 0) != WAIT_TIMEOUT) return 0;
        const auto image = mp::windows::find_mapped_image(entry.key);
        if (image) {
            if (WaitForSingleObject(entry.cancel, 0) != WAIT_TIMEOUT) return 0;
            *entry.image = image;
            entry.installation = mp_install_signature_hooks(entry.group, image, entry.hooks, entry.count);
            break;
        }
        if (WaitForSingleObject(entry.cancel, 250) != WAIT_TIMEOUT) return 0;
    }

    char message[128];
    _snprintf_s(message, _countof(message), _TRUNCATE, "mapped hook group %llu: result=%d",
                static_cast<unsigned long long>(entry.group), entry.installation);
    mp_log(message);
    return 0;
}

void join(mapped_hooks& entry)
{
    if (!entry.worker) return;
    SetEvent(entry.cancel);
    WaitForSingleObject(entry.worker, INFINITE);
    CloseHandle(entry.worker);
    CloseHandle(entry.cancel);
    entry.worker = nullptr;
    entry.cancel = nullptr;
}

void release(mapped_hooks& entry)
{
    *entry.image = nullptr;
    FreeLibrary(entry.owner);
}
}

mp_result MP_CALL mp_start_mapped_image_hooks(uint64_t group, const mp_mapped_image_key* key,
    const mp_signature_hook* hooks, uint32_t count, HMODULE* image)
{
    if (!group || !key || !key->size_of_image || !hooks || !count || !image || !hooks[0].detour)
        return MP_INVALID_ARGUMENT;

    if (const auto found = groups.find(group); found != groups.end()) {
        auto& entry = found->second;
        if (entry.hooks != hooks || entry.count != count || entry.image != image ||
            entry.key.machine != key->machine || entry.key.timestamp != key->timestamp ||
            entry.key.size_of_image != key->size_of_image || entry.key.entry_rva != key->entry_rva)
            return MP_INVALID_ARGUMENT;
        if (!entry.stopped) return MP_BUSY;
        if (entry.installation != MP_OK) return MP_HOOK_CLEANUP_ERROR;
        const auto result = mp::windows::enable_hook_group(group);
        if (result == MP_OK || result == MP_HOOK_CLEANUP_ERROR) entry.stopped = false;
        return result;
    }

    const auto initialized = mp_runtime_initialize(nullptr);
    if (initialized != MP_OK) return initialized;

    try {
        const auto position = groups.try_emplace(group, mapped_hooks{group, *key, hooks, count, image}).first;
        auto& entry = position->second;
        if (!GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS,
                                reinterpret_cast<LPCWSTR>(hooks[0].detour), &entry.owner)) {
            groups.erase(position);
            return MP_RUNTIME_ERROR;
        }

        *image = nullptr;
        entry.cancel = CreateEventW(nullptr, TRUE, FALSE, nullptr);
        if (entry.cancel) entry.worker = CreateThread(nullptr, 0, install, &entry, 0, nullptr);
        if (entry.worker) return MP_OK;

        if (entry.cancel) CloseHandle(entry.cancel);
        release(entry);
        groups.erase(position);
        return MP_RUNTIME_ERROR;
    } catch (const std::bad_alloc&) {
        return MP_OUT_OF_MEMORY;
    }
}

mp_result MP_CALL mp_stop_mapped_image_hooks(uint64_t group)
{
    const auto position = groups.find(group);
    if (position == groups.end()) return MP_OK;

    auto& entry = position->second;
    join(entry);
    if (entry.installation != MP_OK && entry.installation != MP_HOOK_CLEANUP_ERROR) {
        release(entry);
        groups.erase(position);
        return MP_OK;
    }

    const auto result = mp_disable_hook_group(group);
    entry.stopped = result == MP_OK;
    return result;
}

namespace mp::windows {
void join_mapped_hook_searches()
{
    for (auto& [group, entry] : groups) join(entry);
}

void release_mapped_hook_groups()
{
    for (auto& [group, entry] : groups) release(entry);
    groups.clear();
}
}
