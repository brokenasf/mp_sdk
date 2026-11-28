#pragma once

#include <mp/runtime/result.h>

namespace gta6 {
class c_hook_story {
public:
    static mp_result hook();
    static mp_result shutdown();
};
}
