#include <windows.h>

int main(int argc, char**)
{
    if (argc != 1) return 1;

    const auto deadline = GetTickCount64() + 20000;
    HMODULE module{};
    while (!(module = GetModuleHandleW(L"adapter.dll"))) {
        if (GetTickCount64() >= deadline) return 3;
        Sleep(10);
    }

    const auto check = reinterpret_cast<bool (*)()>(GetProcAddress(module, "mp_launcher_fixture_check"));
    const bool valid = GetModuleHandleW(L"mp_game.dll") && check && check();

    // Give the launcher time to observe the load and simulate closing.
    Sleep(500);
    return valid ? 0 : 2;
}
