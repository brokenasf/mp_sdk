#include "mp_runtime.h"
#include "platform/windows/module.hpp"

namespace mp::windows {
HMODULE module = nullptr;
}

BOOL WINAPI DllMain(HMODULE module, DWORD reason, LPVOID)
{
    if (reason == DLL_PROCESS_ATTACH)
        mp::windows::module = module;
    return TRUE;
}
