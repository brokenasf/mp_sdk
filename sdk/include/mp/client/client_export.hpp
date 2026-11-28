#pragma once

#if defined(_WIN32)
#  if defined(MP_CLIENT_BUILD)
#    define MP_CLIENT_API __declspec(dllexport)
#  else
#    define MP_CLIENT_API __declspec(dllimport)
#  endif
#else
#  define MP_CLIENT_API __attribute__((visibility("default")))
#endif
