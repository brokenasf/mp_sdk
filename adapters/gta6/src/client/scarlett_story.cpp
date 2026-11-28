#include "scarlett_story.hpp"

#include <mp/runtime/lifecycle.h>
#include <mp/runtime/native_hook.h>

#include <windows.h>

#include <array>
#include <atomic>
#include <cstdint>

namespace {
using address = std::uintptr_t;
using run_script = void (MP_CALL*)(void*, std::uint32_t);

constexpr std::uint64_t story_hook_group = 0x4754413653544F52;
constexpr DWORD scarlett_image_size = 0x0B06D000;
constexpr DWORD scarlett_timestamp = 0x6AF783D4;
constexpr DWORD scarlett_entry = 0x056A1EC8;
constexpr address script_runner = 0x029D1780;
constexpr address slot_allocator = 0x03DEC030;
constexpr address script_vtable = 0x06308290;
constexpr address initial_load_latch = 0x092E0460;
constexpr address loading_state = 0x07453ED0;
constexpr address local_actor = 0x0AB56E38;
constexpr address mode_context = 0x0AAE3B70;
constexpr address mode_key_offset = 0x40;
constexpr address mode_stage_offset = 0x7C;
constexpr address bound_program_offset = 0x270;
constexpr address slot_program_key_offset = 0x2B8;
constexpr address slot_instance_offset = 0x348;
constexpr address program_key_offset = 0x10;
constexpr std::uint32_t story000 = 0x5B5EEFFE;
constexpr std::uint32_t storyhubs = 0x074C5C69;
constexpr std::uint32_t loaded_story_stage = 7;

constexpr std::array<std::uint8_t, 19> runner_bytes{
    0x56, 0x57, 0x48, 0x83, 0xEC, 0x28, 0x80, 0xB9, 0x9D, 0x03,
    0x00, 0x00, 0x00, 0x0F, 0x85, 0x9B, 0x00, 0x00, 0x00
};
constexpr std::array<std::uint8_t, 11> slot_allocator_bytes{
    0x56, 0x57, 0x53, 0x48, 0x83, 0xEC, 0x20, 0x31, 0xC0, 0x85, 0xC9
};

HANDLE stop_search{};
HANDLE search_thread{};
// The guest image and trampoline stay mapped for the lifetime of the host.
address image{};
void* original{};
bool installed{};
std::atomic_bool suppressed{false};

template<class T>
bool read(address at, T& value) noexcept
{
    SIZE_T size{};
    return ReadProcessMemory(GetCurrentProcess(), reinterpret_cast<const void*>(at),
                             &value, sizeof(value), &size) && size == sizeof(value);
}

bool scarlett_image(address base) noexcept
{
    IMAGE_DOS_HEADER dos{};
    if (!read(base, dos) || dos.e_magic != IMAGE_DOS_SIGNATURE ||
        dos.e_lfanew < static_cast<LONG>(sizeof(dos)) || dos.e_lfanew > 0x1000) return false;
    IMAGE_NT_HEADERS64 nt{};
    if (!read(base + dos.e_lfanew, nt) || nt.Signature != IMAGE_NT_SIGNATURE ||
        nt.FileHeader.Machine != IMAGE_FILE_MACHINE_AMD64 ||
        nt.FileHeader.TimeDateStamp != scarlett_timestamp ||
        nt.OptionalHeader.Magic != IMAGE_NT_OPTIONAL_HDR64_MAGIC ||
        nt.OptionalHeader.SizeOfImage != scarlett_image_size ||
        nt.OptionalHeader.AddressOfEntryPoint != scarlett_entry) return false;

    std::array<std::uint8_t, runner_bytes.size()> runner{};
    std::array<std::uint8_t, slot_allocator_bytes.size()> allocator{};
    address virtual_runner{};
    return read(base + script_runner, runner) && runner == runner_bytes &&
           read(base + slot_allocator, allocator) && allocator == slot_allocator_bytes &&
           read(base + script_vtable + 0x18, virtual_runner) && virtual_runner == base + script_runner;
}

address find_image() noexcept
{
    // VIctory can map the guest PE without registering it in the host loader.
    MEMORY_BASIC_INFORMATION region{};
    for (address cursor = 0; VirtualQuery(reinterpret_cast<const void*>(cursor), &region, sizeof(region));) {
        const auto base = reinterpret_cast<address>(region.BaseAddress);
        if (region.State == MEM_COMMIT && region.AllocationBase == region.BaseAddress &&
            !(region.Protect & (PAGE_GUARD | PAGE_NOACCESS)) && scarlett_image(base)) return base;
        const auto next = base + region.RegionSize;
        if (next <= cursor) break;
        cursor = next;
    }
    return 0;
}

bool world_loaded() noexcept
{
    std::uint8_t latch{};
    std::uint32_t loading{}, key{}, stage{};
    address mode{}, actor{};
    return read(image + initial_load_latch, latch) && latch == 1 &&
           read(image + loading_state, loading) && loading == 0 &&
           read(image + local_actor, actor) && actor &&
           read(image + mode_context, mode) && mode &&
           read(mode + mode_key_offset, key) && key == story000 &&
           read(mode + mode_stage_offset, stage) && stage == loaded_story_stage;
}

void MP_CALL run_slot(void* context, std::uint32_t flags)
{
    if (suppressed.load(std::memory_order_acquire) && context) {
        const auto slot = reinterpret_cast<address>(context);
        std::uint32_t key{}, instance{}, program_key{};
        address vtable{}, program{};
        if (read(slot + slot_program_key_offset, key) && (key == story000 || key == storyhubs) &&
            read(slot, vtable) && vtable == image + script_vtable &&
            read(slot + slot_instance_offset, instance) && instance &&
            read(slot + bound_program_offset, program) && program &&
            read(program + program_key_offset, program_key) && program_key == key && world_loaded()) return;
    }
    reinterpret_cast<run_script>(original)(context, flags);
}

DWORD WINAPI install_story_hook(void* module) noexcept
{
    for (unsigned attempt = 0; attempt < 240; ++attempt) {
        if (WaitForSingleObject(stop_search, 0) != WAIT_TIMEOUT) break;
        const auto guest = find_image();
        if (guest) {
            if (mp_runtime_initialize(nullptr) != MP_OK) break;
            // Keep the callback and trampoline valid if the launcher unloads its DLL.
            HMODULE pinned{};
            if (!GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_PIN,
                                    reinterpret_cast<LPCWSTR>(&run_slot), &pinned)) break;
            image = guest;
            const mp_native_hook hook{"GTA VI Scarlett script slot", reinterpret_cast<void*>(guest + script_runner),
                                      reinterpret_cast<void*>(&run_slot), &original};
            const auto result = mp_install_hook_group(story_hook_group, &hook, 1);
            if (result == MP_OK) {
                installed = true;
                suppressed.store(true, std::memory_order_release);
                mp_log("GTA VI Scarlett: story script hook installed");
            } else {
                mp_log("GTA VI Scarlett: story script hook installation failed");
            }
            break;
        }
        if (WaitForSingleObject(stop_search, 250) != WAIT_TIMEOUT) break;
    }
    FreeLibraryAndExitThread(static_cast<HMODULE>(module), 0);
}
}

mp_result gta6::start_scarlett_story_hook() noexcept
{
    if (search_thread) return MP_BUSY;
    if (installed) {
        suppressed.store(true, std::memory_order_release);
        return MP_OK;
    }
    if (original) return MP_HOOK_CLEANUP_ERROR;
    HMODULE module{};
    if (!GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS,
                            reinterpret_cast<LPCWSTR>(&install_story_hook), &module)) return MP_RUNTIME_ERROR;
    stop_search = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    if (stop_search) search_thread = CreateThread(nullptr, 0, install_story_hook, module, 0, nullptr);
    if (search_thread) return MP_OK;
    if (stop_search) CloseHandle(stop_search);
    stop_search = nullptr;
    FreeLibrary(module);
    return MP_RUNTIME_ERROR;
}

void gta6::stop_scarlett_story_hook() noexcept
{
    if (search_thread) {
        SetEvent(stop_search);
        WaitForSingleObject(search_thread, INFINITE);
        CloseHandle(search_thread);
        CloseHandle(stop_search);
        search_thread = nullptr;
        stop_search = nullptr;
    }
    suppressed.store(false, std::memory_order_release);
}
