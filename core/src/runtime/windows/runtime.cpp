#include "mp_runtime.h"
#include "platform/windows/diagnostics/crash_log.hpp"
#include "platform/windows/diagnostics/log.hpp"
#include "hooking/hooking.hpp"
#include "memory/windows/patch.hpp"
#include "platform/windows/module.hpp"

namespace {
enum class runtime_state { stopped, running, stopping };
runtime_state state = runtime_state::stopped;
}

mp_result MP_CALL mp_runtime_initialize(const wchar_t* log_directory)
{
    if (state == runtime_state::running) return MP_OK;
    if (state == runtime_state::stopping) return MP_BUSY;
    if (!mp::windows::start_log(log_directory)) return MP_RUNTIME_ERROR;

    // Keep the DLL mapped through process exit once it can receive exception callbacks.
    HMODULE pinned = nullptr;
    if (!GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_PIN,
                            reinterpret_cast<LPCWSTR>(mp::windows::module), &pinned)) {
        mp::windows::stop_log();
        return MP_RUNTIME_ERROR;
    }

    if (!mp::windows::start_hooks() || !mp::windows::start_crash_reporting(log_directory)) {
        mp_log("runtime initialization failed");
        state = runtime_state::stopping;
        mp_runtime_shutdown();
        return MP_RUNTIME_ERROR;
    }

    mp::windows::start_patches();
    state = runtime_state::running;
    mp_log("runtime initialized");
    return MP_OK;
}

mp_result MP_CALL mp_runtime_shutdown()
{
    if (state == runtime_state::stopped) return MP_OK;
    const auto overlay_result = mp_imgui_detach_dx11();
    if (overlay_result != MP_OK) return overlay_result;

    state = runtime_state::stopping;
    mp::windows::join_mapped_hook_searches();
    if (!mp::windows::stop_hooks()) return MP_RUNTIME_ERROR;
    mp::windows::release_mapped_hook_groups();
    if (!mp::windows::stop_patches()) return MP_PATCH_CLEANUP_ERROR;
    if (!mp::windows::stop_crash_reporting()) return MP_RUNTIME_ERROR;

    mp_log("runtime stopped");
    mp::windows::stop_log();
    state = runtime_state::stopped;
    return MP_OK;
}
