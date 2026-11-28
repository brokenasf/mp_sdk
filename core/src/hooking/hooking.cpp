#include "mp_runtime.h"
#include "hooking/hooking.hpp"
#include "hooking/hook_scope.hpp"
#include "minhook/minhook.hpp"

#include <algorithm>
#include <cstdio>
#include <mutex>
#include <new>
#include <vector>

namespace {
struct installed_hook {
    uint64_t group;
    void* target;
    void** original;
    char name[128];
};

std::mutex hooks_mutex;
std::vector<installed_hook> installed;
bool initialized = false;

bool check(MH_STATUS status, const char* operation, const char* name = nullptr)
{
    if (status == MH_OK) return true;
    char line[256];
    _snprintf_s(line, _countof(line), _TRUNCATE, "MinHook %s %s: %s", operation,
                name ? name : "", MH_StatusToString(status));
    mp_log(line);
    return false;
}

bool disable(const installed_hook& hook)
{
    const mp::windows::hook_scope scope(hook.name);
    const auto status = MH_DisableHook(hook.target);
    return status == MH_ERROR_DISABLED || check(status, "disable", hook.name);
}

bool remove_at(size_t index)
{
    const auto hook = installed[index];
    const mp::windows::hook_scope scope(hook.name);
    if (!disable(hook) || !check(MH_RemoveHook(hook.target), "remove", hook.name)) return false;

    if (hook.original) *hook.original = nullptr;
    installed.erase(installed.begin() + static_cast<std::ptrdiff_t>(index));
    return true;
}

bool remove_from(size_t first)
{
    bool ok = true;
    for (size_t i = installed.size(); i > first; --i) {
        if (!remove_at(i - 1)) ok = false;
    }
    return ok;
}
}

namespace mp::windows {
bool start_hooks()
{
    const std::lock_guard lock(hooks_mutex);
    if (initialized) return true;
    initialized = check(MH_Initialize(), "initialize");
    return initialized;
}

bool stop_hooks()
{
    const std::lock_guard lock(hooks_mutex);
    if (!initialized) return true;
    if (!remove_from(0) || !check(MH_Uninitialize(), "uninitialize")) return false;
    initialized = false;
    return true;
}
mp_result enable_hook_group(uint64_t group)
{
    const std::lock_guard lock(hooks_mutex);
    if (!initialized) return MP_RUNTIME_ERROR;
    bool found = false;
    for (const auto& hook : installed) {
        if (hook.group != group) continue;
        found = true;
        const hook_scope scope(hook.name);
        const auto status = MH_EnableHook(hook.target);
        if (status == MH_ERROR_ENABLED || check(status, "enable", hook.name)) continue;

        bool rolled_back = true;
        for (const auto& member : installed) {
            if (member.group == group && !disable(member)) rolled_back = false;
        }
        return rolled_back ? MP_RUNTIME_ERROR : MP_HOOK_CLEANUP_ERROR;
    }
    return found ? MP_OK : MP_INVALID_ARGUMENT;
}
}

mp_result MP_CALL mp_install_hooks(const mp_native_hook* hooks, uint32_t count)
{
    return mp_install_hook_group(0, hooks, count);
}

mp_result MP_CALL mp_install_hook_group(uint64_t group, const mp_native_hook* hooks, uint32_t count)
{
    const std::lock_guard lock(hooks_mutex);
    if (!initialized) return MP_RUNTIME_ERROR;
    if (!hooks || !count) return MP_INVALID_ARGUMENT;

    for (uint32_t i = 0; i < count; ++i) {
        const auto& hook = hooks[i];
        if (!hook.target || !hook.detour || hook.target == hook.detour) return MP_INVALID_ARGUMENT;
        const auto same = [&hook](const auto& other) {
            return other.target == hook.target || (hook.original && other.original == hook.original);
        };
        if (std::any_of(installed.begin(), installed.end(), same) || std::any_of(hooks, hooks + i, same))
            return MP_INVALID_ARGUMENT;
    }

    const size_t first = installed.size();
    if (count > installed.max_size() - first) return MP_OUT_OF_MEMORY;
    try {
        installed.reserve(first + count);
    } catch (const std::bad_alloc&) {
        return MP_OUT_OF_MEMORY;
    }

    for (uint32_t i = 0; i < count; ++i) {
        const auto& hook = hooks[i];
        installed_hook record{group, hook.target, hook.original, {}};
        if (hook.name) strncpy_s(record.name, hook.name, _TRUNCATE);

        const mp::windows::hook_scope scope(record.name);
        if (!check(MH_CreateHook(hook.target, hook.detour, hook.original), "create", record.name)) {
            return remove_from(first) ? MP_RUNTIME_ERROR : MP_HOOK_CLEANUP_ERROR;
        }
        installed.push_back(record);
    }

    for (size_t i = first; i < installed.size(); ++i) {
        const auto& hook = installed[i];
        const mp::windows::hook_scope scope(hook.name);
        if (!check(MH_EnableHook(hook.target), "enable", hook.name)) {
            return remove_from(first) ? MP_RUNTIME_ERROR : MP_HOOK_CLEANUP_ERROR;
        }
    }
    return MP_OK;
}

mp_result MP_CALL mp_remove_hook(void* target)
{
    const std::lock_guard lock(hooks_mutex);
    if (!initialized) return MP_RUNTIME_ERROR;
    if (!target) return MP_INVALID_ARGUMENT;

    for (size_t i = 0; i < installed.size(); ++i) {
        if (installed[i].target == target) return remove_at(i) ? MP_OK : MP_HOOK_CLEANUP_ERROR;
    }
    return MP_INVALID_ARGUMENT;
}

mp_result MP_CALL mp_disable_hook_group(uint64_t group)
{
    const std::lock_guard lock(hooks_mutex);
    if (!initialized) return MP_RUNTIME_ERROR;
    bool ok = true;
    for (size_t i = installed.size(); i > 0; --i) {
        const auto& hook = installed[i - 1];
        if (hook.group == group && !disable(hook)) ok = false;
    }
    return ok ? MP_OK : MP_HOOK_CLEANUP_ERROR;
}

mp_result MP_CALL mp_remove_hook_group(uint64_t group)
{
    const std::lock_guard lock(hooks_mutex);
    if (!initialized) return MP_RUNTIME_ERROR;
    bool ok = true;
    for (size_t i = installed.size(); i > 0; --i) {
        if (installed[i - 1].group == group && !remove_at(i - 1)) ok = false;
    }
    return ok ? MP_OK : MP_HOOK_CLEANUP_ERROR;
}
