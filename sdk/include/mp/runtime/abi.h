#ifndef MP_SDK_RUNTIME_ABI_H
#define MP_SDK_RUNTIME_ABI_H

#include <stdint.h>

#if defined(_WIN32)
#  if defined(MP_GAME_BUILD)
#    define MP_API __declspec(dllexport)
#  else
#    define MP_API __declspec(dllimport)
#  endif
#  define MP_CALL __cdecl
#else
#  define MP_API __attribute__((visibility("default")))
#  define MP_CALL
#endif

#endif
