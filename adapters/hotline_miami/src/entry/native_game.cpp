#include "native_game.hpp"
#include "hotline_miami_game.hpp"
#include "player_pose.hpp"
#include "vendor/minhook/minhook.hpp"

#include <mp/adapter/windows_launch.hpp>
#include <mp/client/adapter_client.hpp>
#include <mp/client/imgui_chat.hpp>

#include <bcrypt.h>
#include <commctrl.h>
#include <shellapi.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cmath>
#include <fstream>
#include <iterator>
#include <memory>
#include <utility>
#include <vector>

namespace {

// Steam build 807902. No game addresses are used until the executable hash matches.
constexpr uintptr_t frame_rva = 0xB2A0;
constexpr uintptr_t request_room_rva = 0x23E30;
constexpr uintptr_t instance_draw_rva = 0x1FAA0;
constexpr uintptr_t sprite_draw_rva = 0x4BAD70;
constexpr uintptr_t present_rva = 0x4DFED0;
constexpr uintptr_t key_state_rva = 0x5990B0;
constexpr uintptr_t button_state_rva = 0x5990F0;
constexpr uintptr_t sprite_index_rva = 0x5559E0;
constexpr uintptr_t set_position_rva = 0x1F3D0;
constexpr uintptr_t room_manager_offset = 0x3BC;
constexpr uintptr_t current_room_offset = 0x704;
constexpr uintptr_t pending_room_offset = 0x9F8;
constexpr uintptr_t instances_offset = 0x3C4;
constexpr uintptr_t instance_type_offset = 0x10;
constexpr uintptr_t instance_position_offset = 0x50;
constexpr uintptr_t instance_destroyed_offset = 0xB4;
constexpr uintptr_t renderer_dc_offset = 0x80;
constexpr uintptr_t renderer_gl_offset = 0x84;
constexpr int arena_room = 111;
constexpr uint32_t arena_player_type = 67;
using hotline_miami::Position;
using hotline_miami::pixels_per_unit;
using hotline_miami::pi;

using InstanceFunction = void (__thiscall*)(void*);
using RoomRequest = void (__thiscall*)(void*, int);
using SetPosition = void (__thiscall*)(void*, double, double);
using SpriteIndex = int (__thiscall*)(void*);
using DrawSprite = void (__cdecl*)(void*, int, double, double, double, double, double, void*, double);
using Present = bool (__thiscall*)(void*);
using InputState = bool (__thiscall*)(void*, int, unsigned);

struct Bridge {
    mp::AdapterLaunch launch;
    std::unique_ptr<mp::AdapterClient> client;
    mp::OpenGLChatOverlay chat;
    HWND window{};
    std::vector<std::unique_ptr<mp_adapter_state>> remotes;
    mp_adapter_state local{};
    Position sampled_position{};
    std::chrono::steady_clock::time_point sampled_at{};
    uint32_t drawn_animation = hotline_miami::pose_ready;
    double drawn_angle{};
    uintptr_t local_instance{};
    DWORD owner{};
    ULONGLONG previous_tick{};
    unsigned frames{};
    bool has_sample{};
    bool player_draw{};
    bool captured_animation{};
    bool closing{};
    bool session_started{};
    std::atomic_bool installing{true};
};

std::atomic<Bridge*> active{};
InstanceFunction original_frame{};
InstanceFunction original_instance_draw{};
DrawSprite original_sprite_draw{};
Present original_present{};
InputState original_key_state{}, original_button_state{};
RoomRequest request_room{};
SetPosition set_position{};
SpriteIndex sprite_index{};

void diagnostic(const char* message) noexcept
{
    OutputDebugStringA(message);
}

template<class T>
bool read(uintptr_t address, T& value) noexcept
{
    SIZE_T size{};
    return ReadProcessMemory(GetCurrentProcess(), reinterpret_cast<const void*>(address),
                             &value, sizeof(value), &size) && size == sizeof(value);
}

bool supported_executable()
{
    wchar_t filename[32768];
    const DWORD length = GetModuleFileNameW(nullptr, filename, static_cast<DWORD>(std::size(filename)));
    if (!length || length >= std::size(filename)) return false;
    std::ifstream input(std::filesystem::path(filename), std::ios::binary | std::ios::ate);
    if (input.tellg() != std::streampos(8059392)) return false;
    std::vector<unsigned char> bytes(8059392);
    input.seekg(0);
    if (!input.read(reinterpret_cast<char*>(bytes.data()), bytes.size())) return false;

    BCRYPT_ALG_HANDLE algorithm{};
    if (BCryptOpenAlgorithmProvider(&algorithm, BCRYPT_SHA256_ALGORITHM, nullptr, 0) < 0) return false;
    std::array<unsigned char, 32> digest{};
    constexpr std::array<unsigned char, 32> expected{
        0x35, 0x1d, 0x09, 0x6e, 0xf0, 0xce, 0x22, 0x1a, 0x31, 0x41, 0x63, 0x07, 0x90, 0x4a, 0x4c, 0x10,
        0xa1, 0x84, 0x87, 0xfb, 0xe4, 0xda, 0x70, 0xbf, 0x2a, 0xc8, 0x34, 0x02, 0x96, 0x14, 0xf8, 0x90
    };
    const auto hashed = BCryptHash(algorithm, nullptr, 0, bytes.data(), static_cast<ULONG>(bytes.size()),
                                   digest.data(), static_cast<ULONG>(digest.size()));
    BCryptCloseAlgorithmProvider(algorithm, 0);
    return hashed >= 0 && digest == expected;
}

uint32_t MP_CALL read_local(mp_adapter_state* state) noexcept
{
    const auto& bridge = *active.load();
    if (!bridge.has_sample) return 0;
    *state = bridge.local;
    return 1;
}

void* MP_CALL spawn_remote(const mp_adapter_entity* entity) noexcept
{
    try {
        return active.load()->remotes.emplace_back(std::make_unique<mp_adapter_state>(entity->state)).get();
    } catch (const std::bad_alloc&) {
        return nullptr;
    }
}

void MP_CALL update_remote(void* handle, const mp_adapter_state* state) noexcept
{
    *static_cast<mp_adapter_state*>(handle) = *state;
}

void MP_CALL destroy_remote(void* handle) noexcept
{
    auto& remotes = active.load()->remotes;
    const auto entry = std::find_if(remotes.begin(), remotes.end(), [handle](const auto& remote) {
        return remote.get() == handle;
    });
    if (entry != remotes.end()) remotes.erase(entry);
}

const hotline_miami::GameV1 game{sizeof(game), hotline_miami::build_id,
                               read_local, spawn_remote, update_remote, destroy_remote};

void clear_local(Bridge& bridge) noexcept
{
    bridge.local_instance = 0;
    bridge.sampled_at = {};
    bridge.drawn_animation = hotline_miami::pose_ready;
    bridge.drawn_angle = 0;
    bridge.local.animation = 0;
    for (auto& axis : bridge.local.velocity) axis = 0;
}

bool read_position(uintptr_t instance, Position& position) noexcept
{
    return read(instance + instance_position_offset, position) &&
        std::isfinite(position.x) && std::isfinite(position.y);
}

bool apply_local_contact(Bridge& bridge, Position& position) noexcept
{
    if (bridge.remotes.empty()) return true;
    const auto start = bridge.sampled_position;
    double progress = 1.0;
    for (const auto& remote : bridge.remotes) {
        if (hotline_miami::has_pose(*remote)) {
            const Position point{remote->position[0] * pixels_per_unit, remote->position[1] * pixels_per_unit};
            progress = std::min(progress, hotline_miami::contact_progress(start, position, point));
        }
    }
    if (progress == 1.0) return true;

    set_position(reinterpret_cast<void*>(bridge.local_instance), start.x + (position.x - start.x) * progress,
                 start.y + (position.y - start.y) * progress);
    return read_position(bridge.local_instance, position);
}

void sample_player(Bridge& bridge, uintptr_t application) noexcept
{
    uintptr_t manager{};
    std::array<uintptr_t, 2> range{};
    const auto previous = std::exchange(bridge.local_instance, 0);
    if (!read(application + instances_offset, manager) || !manager || !read(manager, range) ||
        !range[0] || range[1] < range[0] || range[1] - range[0] > 8192 * sizeof(uintptr_t)) {
        clear_local(bridge);
        return;
    }

    Position position{};
    for (auto slot = range[0]; slot < range[1]; slot += sizeof(uintptr_t)) {
        uintptr_t instance{};
        uint32_t type{};
        uint8_t destroyed{};
        if (!read(slot, instance) || !instance ||
            !read(instance + instance_type_offset, type) || type != arena_player_type ||
            !read(instance + instance_destroyed_offset, destroyed) || destroyed) continue;
        if (bridge.local_instance) {
            clear_local(bridge);
            return;
        }
        if (!read_position(instance, position)) continue;
        bridge.local_instance = instance;
    }
    if (!bridge.local_instance) {
        clear_local(bridge);
        return;
    }

    const auto now = std::chrono::steady_clock::now();
    const auto seconds = std::chrono::duration<double>(now - bridge.sampled_at).count();
    const bool continuous = previous == bridge.local_instance && seconds > 0 && seconds <= 0.2;
    if (continuous && !apply_local_contact(bridge, position)) {
        clear_local(bridge);
        return;
    }
    if (previous != bridge.local_instance) {
        bridge.drawn_animation = hotline_miami::pose_ready;
        bridge.drawn_angle = 0;
    }

    mp_adapter_state state{};
    state.position[0] = static_cast<float>(position.x / pixels_per_unit);
    state.position[1] = static_cast<float>(position.y / pixels_per_unit);
    if (continuous) {
        state.velocity[0] = static_cast<float>((position.x - bridge.sampled_position.x) / (pixels_per_unit * seconds));
        state.velocity[1] = static_cast<float>((position.y - bridge.sampled_position.y) / (pixels_per_unit * seconds));
    }
    const auto half_angle = std::remainder(bridge.drawn_angle, 360.0) * pi / 360.0;
    state.rotation[2] = static_cast<float>(std::sin(half_angle));
    state.rotation[3] = static_cast<float>(std::cos(half_angle));
    state.animation = bridge.drawn_animation;
    bridge.sampled_position = position;
    bridge.sampled_at = now;
    bridge.local = state;
    bridge.has_sample = true;
}

bool maintain_arena(uintptr_t application) noexcept
{
    uintptr_t manager{}, room{};
    int current = -1, pending = -1;
    if (!read(application + room_manager_offset, manager) || !manager ||
        !read(manager + current_room_offset, room) || !room || !read(room + 4, current) ||
        !read(manager + pending_room_offset, pending)) return false;
    if (current != arena_room || (pending != -1 && pending != arena_room)) {
        if (pending != arena_room) request_room(reinterpret_cast<void*>(manager), arena_room);
        return false;
    }
    return pending == -1;
}

void stop(Bridge& bridge) noexcept
{
    bridge.closing = true;
    bridge.chat.shutdown();
    if (bridge.client) {
        bridge.client->disconnect();
        bridge.client->tick(0);
        bridge.client->shutdown();
        bridge.client.reset();
    }
}

void remove_if_stopped(Bridge& bridge) noexcept
{
    if (!bridge.closing || bridge.frames || bridge.installing.load()) return;
    if (MH_Uninitialize() != MH_OK) return;
    active.store(nullptr);
    delete &bridge;
}

LRESULT CALLBACK window_proc(HWND window, UINT message, WPARAM wparam, LPARAM lparam,
                             UINT_PTR id, DWORD_PTR context)
{
    auto& bridge = *reinterpret_cast<Bridge*>(context);
    if (message == WM_NCDESTROY) {
        RemoveWindowSubclass(window, window_proc, id);
        stop(bridge);
        remove_if_stopped(bridge);
    } else if (bridge.client && bridge.chat.message(window, message, wparam, lparam, *bridge.client)) {
        return 0;
    }
    return DefSubclassProc(window, message, wparam, lparam);
}

BOOL CALLBACK find_window(HWND window, LPARAM parameter)
{
    if (!IsWindowVisible(window) || GetWindow(window, GW_OWNER)) return TRUE;
    *reinterpret_cast<HWND*>(parameter) = window;
    return FALSE;
}

bool bind_window(Bridge& bridge, HWND window, DWORD thread)
{
    if (!window || GetWindowThreadProcessId(window, nullptr) != thread) return false;
    if (window != bridge.window) {
        if (!SetWindowSubclass(window, window_proc, 1, reinterpret_cast<DWORD_PTR>(&bridge))) return false;
        if (bridge.window && !RemoveWindowSubclass(bridge.window, window_proc, 1)) {
            RemoveWindowSubclass(window, window_proc, 1);
            return false;
        }
        bridge.window = window;
    }
    bridge.owner = thread;
    return true;
}

void bind_window(Bridge& bridge, DWORD thread)
{
    HWND window{};
    EnumThreadWindows(thread, find_window, reinterpret_cast<LPARAM>(&window));
    bind_window(bridge, window, thread);
}

void start_session(Bridge& bridge)
{
    bridge.session_started = true;
    mp::ClientCallbacks callbacks;
    callbacks.connected = [&bridge](const mp::SessionInfo&) {
        if (!bridge.launch.signal_ready()) diagnostic("Hotline Miami: could not signal launcher readiness.\n");
    };
    auto client = std::make_unique<mp::AdapterClient>(std::move(callbacks));
    if (client->load(bridge.launch.module) != MP_OK ||
        !client->connect(bridge.launch.address, bridge.launch.port, bridge.launch.nickname)) {
        diagnostic("Hotline Miami: adapter session failed to start.\n");
        return;
    }
    bridge.client = std::move(client);
}

void __fastcall frame(void* application, void*)
{
    auto& bridge = *active.load();
    ++bridge.frames;
    const auto app = reinterpret_cast<uintptr_t>(application);
    if (!bridge.closing && !bridge.installing.load()) {
        if (!bridge.owner) bind_window(bridge, GetCurrentThreadId());
        if (bridge.owner && !maintain_arena(app)) clear_local(bridge);
    }
    original_frame(application);
    if (!bridge.closing && bridge.owner) {
        try {
            const auto now = GetTickCount64();
            const auto elapsed = bridge.previous_tick ?
                static_cast<uint32_t>(std::min<ULONGLONG>(now - bridge.previous_tick, 1000)) : 0;
            bridge.previous_tick = now;
            if (maintain_arena(app)) sample_player(bridge, app);
            else clear_local(bridge);
            if (!bridge.session_started && bridge.local_instance) start_session(bridge);
            if (bridge.client) bridge.client->tick(elapsed);
        } catch (const std::exception&) {
            diagnostic("Hotline Miami: adapter tick failed.\n");
        }
    }
    --bridge.frames;
    remove_if_stopped(bridge);
}

void __fastcall instance_draw(void* instance, void*)
{
    auto& bridge = *active.load();
    const auto was_player_draw = bridge.player_draw;
    bridge.player_draw = bridge.local_instance == reinterpret_cast<uintptr_t>(instance);
    if (bridge.player_draw) bridge.captured_animation = false;
    original_instance_draw(instance);
    bridge.player_draw = was_player_draw;
}

void __cdecl sprite_draw(void* sprite, int image, double x, double y, double sx, double sy,
                         double rotation, void* color, double alpha)
{
    original_sprite_draw(sprite, image, x, y, sx, sy, rotation, color, alpha);
    auto& bridge = *active.load();
    if (!bridge.player_draw || bridge.captured_animation || !sprite) return;
    const auto dx = x - bridge.local.position[0] * pixels_per_unit;
    const auto dy = y - bridge.local.position[1] * pixels_per_unit;
    if (std::abs(dx) > 8 || std::abs(dy) > 8) return;
    const auto animation = hotline_miami::encode_animation(sprite_index(sprite), image);
    if (animation == hotline_miami::pose_ready || !std::isfinite(rotation)) return;
    bridge.drawn_animation = animation;
    bridge.drawn_angle = rotation;
    bridge.captured_animation = true;
    for (const auto& remote : bridge.remotes) {
        int remote_sprite{}, remote_image{};
        if (!hotline_miami::decode_animation(remote->animation, remote_sprite, remote_image)) continue;
        const auto remote_angle = std::atan2(remote->rotation[2], remote->rotation[3]) * 360.0 / pi;
        // This draw entry resolves the sprite exclusively through the two-word argument's +4 getter.
        std::array<int, 2> remote_sprite_argument{0, remote_sprite};
        original_sprite_draw(remote_sprite_argument.data(), remote_image, remote->position[0] * pixels_per_unit + dx,
                             remote->position[1] * pixels_per_unit + dy, sx, sy,
                             remote_angle, color, alpha);
    }
}

bool __fastcall present(void* renderer, void*)
{
    auto& bridge = *active.load();
    const auto thread = GetCurrentThreadId();
    if (!bridge.closing && bridge.client && bridge.owner == thread) {
        try {
            const auto address = reinterpret_cast<uintptr_t>(renderer);
            HDC dc{};
            HGLRC context{};
            if (read(address + renderer_dc_offset, dc) && read(address + renderer_gl_offset, context) && context) {
                const auto window = GetAncestor(WindowFromDC(dc), GA_ROOT);
                if (window == bridge.window || bind_window(bridge, window, thread))
                    bridge.chat.render(window, dc, *bridge.client, context);
            }
        } catch (const std::exception&) {
            bridge.chat.shutdown();
        }
    }
    return original_present(renderer);
}

bool capture_game_input()
{
    auto& bridge = *active.load();
    return bridge.owner == GetCurrentThreadId() && bridge.client && bridge.chat.capturing(*bridge.client);
}

bool __fastcall key_state(void* input, void*, int key, unsigned device)
{
    return !capture_game_input() && original_key_state(input, key, device);
}

bool __fastcall button_state(void* input, void*, int button, unsigned device)
{
    return !capture_game_input() && original_button_state(input, button, device);
}

bool install()
{
    const auto image = reinterpret_cast<uintptr_t>(GetModuleHandleW(nullptr));
    request_room = reinterpret_cast<RoomRequest>(image + request_room_rva);
    set_position = reinterpret_cast<SetPosition>(image + set_position_rva);
    sprite_index = reinterpret_cast<SpriteIndex>(image + sprite_index_rva);
    if (MH_Initialize() != MH_OK) return false;
    if (MH_CreateHook(reinterpret_cast<void*>(image + frame_rva), reinterpret_cast<void*>(&frame),
                      reinterpret_cast<void**>(&original_frame)) == MH_OK &&
        MH_CreateHook(reinterpret_cast<void*>(image + instance_draw_rva), reinterpret_cast<void*>(&instance_draw),
                      reinterpret_cast<void**>(&original_instance_draw)) == MH_OK &&
        MH_CreateHook(reinterpret_cast<void*>(image + sprite_draw_rva), reinterpret_cast<void*>(&sprite_draw),
                      reinterpret_cast<void**>(&original_sprite_draw)) == MH_OK &&
        MH_CreateHook(reinterpret_cast<void*>(image + present_rva), reinterpret_cast<void*>(&present),
                      reinterpret_cast<void**>(&original_present)) == MH_OK &&
        MH_CreateHook(reinterpret_cast<void*>(image + key_state_rva), reinterpret_cast<void*>(&key_state),
                      reinterpret_cast<void**>(&original_key_state)) == MH_OK &&
        MH_CreateHook(reinterpret_cast<void*>(image + button_state_rva), reinterpret_cast<void*>(&button_state),
                      reinterpret_cast<void**>(&original_button_state)) == MH_OK &&
        MH_EnableHook(MH_ALL_HOOKS) == MH_OK) return true;
    MH_Uninitialize();
    return false;
}

}

const hotline_miami::GameV1* hotline_miami::native_game() noexcept
{
    const auto* bridge = active.load();
    return bridge && bridge->owner == GetCurrentThreadId() ? &game : nullptr;
}

extern "C" DWORD WINAPI OrvexInitialize(void* parameter) noexcept
{
    if (!parameter || *static_cast<const DWORD*>(parameter) != 1) return 3;
    try {
        int argc{};
        using Arguments = std::unique_ptr<wchar_t*, decltype(&LocalFree)>;
        const Arguments argv(CommandLineToArgvW(GetCommandLineW(), &argc), LocalFree);
        if (!argv || !supported_executable()) return 3;
        auto launch = mp::parse_adapter_launch(argc, argv.get());
        if (!launch || launch->ready_event.empty()) return 3;

        auto bridge = std::make_unique<Bridge>();
        bridge->launch = std::move(*launch);
        Bridge* previous = nullptr;
        if (!active.compare_exchange_strong(previous, bridge.get())) return 3;
        if (!install()) {
            active.store(nullptr);
            return 3;
        }
        bridge.release()->installing.store(false);
        return 0;
    } catch (const std::exception&) {
        return 3;
    }
}
