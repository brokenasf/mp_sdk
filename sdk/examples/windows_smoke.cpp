#include "mp_runtime.h"
#include "imgui.h"

#include <d3d11.h>
#include <wrl/client.h>

#include <algorithm>
#include <filesystem>
#include <cstdio>

#pragma section(".mptest", read, execute)
__declspec(allocate(".mptest")) extern const unsigned char signature_fixture[] = {
    0x62, 0xBD, 0x48, 0x39, 0xF8, 0x22, 0xE6, 0x51,
    0x71, 0x92, 0xA4, 0xCD, 0x71, 0x92, 0xA4, 0xCD,
    0x48, 0x8D, 0x05, 0x00, 0x00, 0x00, 0x00, 0xA7, 0xE7, 0x7A
};
#include <fstream>
#include <iostream>
#include <iterator>
#include <memory>
#include <new>
#include <string>
#include <thread>

namespace {
using Microsoft::WRL::ComPtr;

#define REQUIRE(condition) do { \
    if (!(condition)) { std::cerr << "Failed: " #condition << " at line " << __LINE__ << '\n'; return false; } \
} while (false)

using test_fn = int (*)(int);
volatile int adjustment = 7;
test_fn original = nullptr;

__declspec(noinline) int local_game_function(int value)
{
    return (value + adjustment) * 2;
}

int detour(int value) { return original(value) + 10; }

bool test_signatures()
{
    const auto module = GetModuleHandleW(nullptr);
    const mp_signature fixed{"fixed", "62 BD 48 ? F8 22 E6 51", MP_SIGNATURE_FUNCTION, 0};
    const mp_signature ambiguous{"ambiguous", "71 92 A4 CD", MP_SIGNATURE_FUNCTION, 0};
    const mp_signature relative{"relative", "48 8D 05 ? ? ? ? A7 E7 7A", MP_SIGNATURE_RIP_RELATIVE, 3};
    const mp_signature missing{"missing", "01 34 89 10 6F 81 A7 D2 1A", MP_SIGNATURE_FUNCTION, 0};
    const mp_signature invalid{"invalid", "? 12 34", MP_SIGNATURE_FUNCTION, 0};
    void* found = nullptr;
    REQUIRE(mp_resolve_signature(module, &fixed, &found) == MP_OK && found == signature_fixture);
#ifdef _WIN64
    REQUIRE(mp_resolve_signature(module, &relative, &found) == MP_OK && found == signature_fixture + 23);
#else
    REQUIRE(mp_resolve_signature(module, &relative, &found) == MP_INVALID_ARGUMENT && !found);
#endif
    REQUIRE(mp_resolve_signature(module, &ambiguous, &found) == MP_SIGNATURE_AMBIGUOUS && !found);
    REQUIRE(mp_resolve_signature(module, &missing, &found) == MP_SIGNATURE_NOT_FOUND && !found);
    REQUIRE(mp_resolve_signature(module, &invalid, &found) == MP_INVALID_ARGUMENT && !found);
    return true;
}

bool test_mapped_image_signatures()
{
    SYSTEM_INFO system{};
    GetSystemInfo(&system);
    const auto page_size = system.dwPageSize;
    const auto image_size = page_size * 2;
    const auto release = [](unsigned char* base) { VirtualFree(base, 0, MEM_RELEASE); };
    const std::unique_ptr<unsigned char, decltype(release)> allocation(
        static_cast<unsigned char*>(VirtualAlloc(nullptr, image_size, MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE)),
        release);
    REQUIRE(allocation);
    auto* base = allocation.get();
    auto* dos = new (base) IMAGE_DOS_HEADER{};
    dos->e_magic = IMAGE_DOS_SIGNATURE;
    dos->e_lfanew = sizeof(*dos);
    auto* nt = new (base + dos->e_lfanew) IMAGE_NT_HEADERS{};
    nt->Signature = IMAGE_NT_SIGNATURE;
    nt->FileHeader.NumberOfSections = 1;
    nt->FileHeader.SizeOfOptionalHeader = sizeof(nt->OptionalHeader);
    nt->OptionalHeader.Magic = IMAGE_NT_OPTIONAL_HDR_MAGIC;
    nt->OptionalHeader.SizeOfImage = image_size;
    auto* section = new (nt + 1) IMAGE_SECTION_HEADER{};
    section->VirtualAddress = page_size;
    section->Misc.VirtualSize = sizeof(signature_fixture);
    section->Characteristics = IMAGE_SCN_MEM_READ | IMAGE_SCN_MEM_EXECUTE;
    auto* code = base + page_size;
    std::copy_n(signature_fixture, sizeof(signature_fixture), code);
    DWORD old_protection{};
    REQUIRE(VirtualProtect(code, page_size, PAGE_EXECUTE_READ, &old_protection));

    const auto module = reinterpret_cast<HMODULE>(base);
    const mp_signature fixed{"mapped image", "62 BD 48 ? F8 22 E6 51", MP_SIGNATURE_FUNCTION, 0};
    const mp_signature ambiguous{"mapped image duplicate", "71 92 A4 CD", MP_SIGNATURE_FUNCTION, 0};
    void* found = nullptr;
    REQUIRE(mp_resolve_signature(module, &fixed, &found) == MP_OK && found == code);
    REQUIRE(mp_resolve_signature(module, &ambiguous, &found) == MP_SIGNATURE_AMBIGUOUS && !found);
    nt->OptionalHeader.SizeOfImage += page_size;
    REQUIRE(mp_resolve_signature(module, &fixed, &found) == MP_RUNTIME_ERROR && !found);
    return true;
}

bool test_cancel_mapped_hooks()
{
    constexpr uint64_t group = 43;
    const mp_mapped_image_key absent{0, 0, 1, 0};
    const mp_signature_hook hooks[]{
        {{"absent image", "62 BD 48", MP_SIGNATURE_FUNCTION, 0}, reinterpret_cast<void*>(detour), nullptr}
    };
    HMODULE image{};
    REQUIRE(mp_start_mapped_image_hooks(group, &absent, hooks, 1, &image) == MP_OK);
    REQUIRE(mp_start_mapped_image_hooks(group, &absent, hooks, 1, &image) == MP_BUSY);
    REQUIRE(mp_stop_mapped_image_hooks(group) == MP_OK && !image);
    REQUIRE(mp_stop_mapped_image_hooks(group) == MP_OK);
    REQUIRE(mp_start_mapped_image_hooks(group, &absent, hooks, 1, &image) == MP_OK);
    REQUIRE(mp_stop_mapped_image_hooks(group) == MP_OK && !image);
    return true;
}

bool test_hooks()
{
    test_fn volatile call = local_game_function;
    REQUIRE(call(5) == 24);
    int data_address = 0;
    const mp_native_hook hook{"test", reinterpret_cast<void*>(local_game_function),
                              reinterpret_cast<void*>(detour), reinterpret_cast<void**>(&original)};
    const mp_native_hook batch[] = {hook, {"invalid", &data_address, reinterpret_cast<void*>(detour), nullptr}};
    REQUIRE(mp_install_hooks(batch, 2) == MP_RUNTIME_ERROR);
    REQUIRE(original == nullptr && call(5) == 24);

    REQUIRE(mp_install_hooks(&hook, 1) == MP_OK);
    REQUIRE(original && call(5) == 34);
    REQUIRE(mp_remove_hook(hook.target) == MP_OK);
    REQUIRE(original == nullptr && call(5) == 24);

    char pattern[14 * 3 + 1]{};
    const auto* code = reinterpret_cast<const unsigned char*>(local_game_function);
    for (size_t i = 0; i < 14; ++i)
        snprintf(pattern + i * 3, sizeof(pattern) - i * 3, "%02X ", code[i]);
    const mp_signature_hook resolved{{"local game function", pattern, MP_SIGNATURE_FUNCTION, 0},
                                      hook.detour, hook.original};
    constexpr uint64_t group = 42;
    REQUIRE(mp_install_signature_hooks(group, GetModuleHandleW(nullptr), &resolved, 1) == MP_OK);
    REQUIRE(call(5) == 34);
    REQUIRE(mp_disable_hook_group(group) == MP_OK);
    REQUIRE(original && original(5) == 24 && call(5) == 24);
    REQUIRE(mp_remove_hook_group(group) == MP_OK && !original);

    // Leave a hook active so the runtime shutdown path also has to remove one.
    REQUIRE(mp_install_hooks(&hook, 1) == MP_OK);
    return true;
}

volatile unsigned char patch_data = 0x34;

bool test_patches()
{
    const auto image = GetModuleHandleW(nullptr);
    const auto code = const_cast<unsigned char*>(signature_fixture);
    const auto data = const_cast<unsigned char*>(&patch_data);
    const unsigned char expected_code[]{0x62, 0xBD};
    const unsigned char replacement_code[]{0x90, 0x90};
    const unsigned char expected_data[]{0x34};
    const unsigned char replacement_data[]{0x55};
    const unsigned char wrong[]{0};
    const mp_native_patch valid[]{{code, expected_code, replacement_code, 2},
                                  {data, expected_data, replacement_data, 1}};
    const mp_native_patch invalid[]{valid[0], {data, wrong, replacement_data, 1}};
    const volatile auto* observed = code;
    MEMORY_BASIC_INFORMATION before{}, after{};
    REQUIRE(VirtualQuery(code, &before, sizeof(before)));
    REQUIRE(mp_apply_patch_group(9, image, invalid, 2) == MP_PATCH_MISMATCH);
    REQUIRE(observed[0] == 0x62 && patch_data == 0x34);
    REQUIRE(mp_apply_patch_group(9, image, valid, 2) == MP_OK);
    REQUIRE(observed[0] == 0x90 && observed[1] == 0x90 && patch_data == 0x55);
    REQUIRE(mp_apply_patch_group(10, image, valid, 2) == MP_INVALID_ARGUMENT);
    REQUIRE(VirtualQuery(code, &after, sizeof(after)) && after.Protect == before.Protect);
    REQUIRE(mp_remove_patch_group(9) == MP_OK);
    REQUIRE(observed[0] == 0x62 && observed[1] == 0xBD && patch_data == 0x34);
    REQUIRE(mp_apply_patch_group(9, image, valid, 2) == MP_OK);
    return true;
}

void raise_first_chance_exception()
{
    __try {
        RaiseException(EXCEPTION_ACCESS_VIOLATION, 0, 0, nullptr);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
    }
}

void MP_CALL draw(void* user)
{
    auto& frames = *static_cast<unsigned*>(user);
    if (++frames == 3) raise_first_chance_exception();
    ImGui::Begin("Multiplayer");
    ImGui::TextUnformatted("ImGui DX11 smoke test");
    ImGui::End();
}

bool test_imgui()
{
    HWND window = CreateWindowExW(0, L"STATIC", L"mp_game", WS_OVERLAPPEDWINDOW,
                                  0, 0, 320, 240, nullptr, nullptr, nullptr, nullptr);
    REQUIRE(window);
    struct window_scope {
        HWND handle;
        ~window_scope() { mp_imgui_shutdown(); DestroyWindow(handle); }
    } owner{window};

    DXGI_SWAP_CHAIN_DESC settings{};
    settings.BufferDesc.Width = 320;
    settings.BufferDesc.Height = 240;
    settings.BufferDesc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
    settings.SampleDesc.Count = 1;
    settings.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
    settings.BufferCount = 1;
    settings.OutputWindow = window;
    settings.Windowed = TRUE;

    ComPtr<IDXGISwapChain> swap_chain;
    REQUIRE(SUCCEEDED(D3D11CreateDeviceAndSwapChain(nullptr, D3D_DRIVER_TYPE_WARP, nullptr, 0,
        nullptr, 0, D3D11_SDK_VERSION, &settings, swap_chain.GetAddressOf(), nullptr, nullptr, nullptr)));
    REQUIRE(mp_imgui_initialize(window, swap_chain.Get()) == MP_OK);
    unsigned frames = 0;
    REQUIRE(mp_imgui_render(draw, &frames) == MP_OK);
    mp_imgui_message(window, WM_MOUSEMOVE, 0, 0);
    mp_imgui_before_resize();
    REQUIRE(SUCCEEDED(swap_chain->ResizeBuffers(0, 400, 300, DXGI_FORMAT_UNKNOWN, 0)));
    REQUIRE(mp_imgui_render(draw, &frames) == MP_OK && frames == 2);
    mp_imgui_shutdown();

    REQUIRE(mp_imgui_attach_dx11(window, swap_chain.Get(), draw, &frames) == MP_OK);
    SendMessageW(window, WM_MOUSEMOVE, 0, 0);
    REQUIRE(SUCCEEDED(swap_chain->Present(0, DXGI_PRESENT_TEST)) && frames == 2);
    REQUIRE(SUCCEEDED(swap_chain->Present(0, 0)) && frames == 3);
    REQUIRE(SUCCEEDED(swap_chain->ResizeBuffers(0, 480, 360, DXGI_FORMAT_UNKNOWN, 0)));
    REQUIRE(SUCCEEDED(swap_chain->Present(0, 0)) && frames == 4);
    REQUIRE(mp_imgui_detach_dx11() == MP_OK);
    REQUIRE(SUCCEEDED(swap_chain->Present(0, 0)) && frames == 4);
    return true;
}

struct endpoint {
    mp_session* session = nullptr;
    mp_session* remote = nullptr;
    unsigned connected = 0;
    unsigned disconnected = 0;
    std::string message;
    ~endpoint() { mp_destroy(session); }
};

void MP_CALL on_event(void* user, mp_event event, mp_peer, const void* data, uint32_t size)
{
    auto& peer = *static_cast<endpoint*>(user);
    if (event == MP_CONNECTED) ++peer.connected;
    if (event == MP_DISCONNECTED) ++peer.disconnected;
    if (event == MP_MESSAGE) peer.message.assign(static_cast<const char*>(data), size);
}

int32_t MP_CALL send(void* user, mp_peer id, const void* data, uint32_t size)
{
    return mp_post(static_cast<endpoint*>(user)->remote, MP_MESSAGE, id, data, size);
}

bool test_sessions()
{
    endpoint client, server;
    const mp_hooks client_hooks{sizeof(mp_hooks), &client, on_event, nullptr, send};
    const mp_hooks server_hooks{sizeof(mp_hooks), &server, on_event, nullptr, send};
    REQUIRE(mp_abi_version() == MP_ABI_VERSION);
    REQUIRE(mp_create(MP_ABI_VERSION, &client_hooks, &client.session) == MP_OK);
    REQUIRE(mp_create(MP_ABI_VERSION, &server_hooks, &server.session) == MP_OK);
    client.remote = server.session;
    server.remote = client.session;
    REQUIRE(mp_post(client.session, MP_CONNECTED, 1, nullptr, 0) == MP_OK);
    REQUIRE(mp_post(server.session, MP_CONNECTED, 1, nullptr, 0) == MP_OK);
    REQUIRE(mp_tick(client.session, 16) == MP_OK && client.connected == 1);
    mp_result foreign_tick = MP_OK;
    mp_result foreign_send = MP_OK;
    std::thread network_thread([&] {
        foreign_tick = mp_tick(client.session, 16);
        foreign_send = mp_send(client.session, 1, "hello", 5);
    });
    network_thread.join();
    REQUIRE(foreign_tick == MP_WRONG_THREAD && foreign_send == MP_WRONG_THREAD);
    REQUIRE(mp_send(client.session, 1, "hello", 5) == MP_OK);
    REQUIRE(mp_tick(server.session, 16) == MP_OK && server.connected == 1 && server.message == "hello");
    REQUIRE(mp_post(client.session, MP_DISCONNECTED, 1, nullptr, 0) == MP_OK);
    REQUIRE(mp_tick(client.session, 16) == MP_OK && client.disconnected == 1);
    REQUIRE(mp_send(client.session, 1, "late", 4) == MP_PEER_UNKNOWN);
    return true;
}

bool contains(const std::filesystem::path& file, const char* expected)
{
    std::ifstream input(file);
    return std::string(std::istreambuf_iterator<char>(input), {}).find(expected) != std::string::npos;
}

bool test_runtime(const std::filesystem::path& directory, bool overlay)
{
    REQUIRE(mp_runtime_initialize(directory.c_str()) == MP_OK);
    mp_log("smoke");
    raise_first_chance_exception();
    REQUIRE(test_signatures());
    REQUIRE(test_mapped_image_signatures());
    REQUIRE(test_cancel_mapped_hooks());
    REQUIRE(test_hooks());
    REQUIRE(test_patches());
    if (overlay) REQUIRE(test_imgui());
    REQUIRE(test_sessions());
    REQUIRE(mp_runtime_shutdown() == MP_OK);
    REQUIRE(patch_data == 0x34);

    test_fn volatile call = local_game_function;
    REQUIRE(original == nullptr && call(5) == 24);
    REQUIRE(contains(directory / "mp_game.log", "smoke"));
    REQUIRE(contains(directory / "mp_game-crashes.log", "first-chance code=0xC0000005"));
    REQUIRE(contains(directory / "mp_game-crashes.log", "#0"));
#ifndef _WIN64
    REQUIRE(contains(directory / "mp_game-crashes.log", "esp=0x"));
    REQUIRE(contains(directory / "mp_game-crashes.log", "eip=0x"));
#endif
    if (overlay) REQUIRE(contains(directory / "mp_game-crashes.log", "hook=DXGI Present"));
    REQUIRE(mp_runtime_initialize(directory.c_str()) == MP_OK);
    REQUIRE(mp_runtime_shutdown() == MP_OK);
    return true;
}
}

int main(int argc, char** argv)
{
    const bool overlay = argc == 1;
    if (!overlay && (argc != 2 || std::string(argv[1]) != "--headless")) return 2;
    wchar_t temp[MAX_PATH]{};
    wchar_t directory[MAX_PATH]{};
    const DWORD length = GetTempPathW(MAX_PATH, temp);
    if (!length || length >= MAX_PATH || !GetTempFileNameW(temp, L"mpg", 0, directory) ||
        !DeleteFileW(directory) || !CreateDirectoryW(directory, nullptr))
        return 1;

    const bool ok = test_runtime(directory, overlay);
    if (!ok) {
        mp_runtime_shutdown();
        std::wcerr << L"Logs: " << directory << L'\n';
        return 1;
    }
    const std::filesystem::path path(directory);
    std::filesystem::remove(path / "mp_game.log");
    std::filesystem::remove(path / "mp_game-crashes.log");
    std::filesystem::remove(path);
    return 0;
}
