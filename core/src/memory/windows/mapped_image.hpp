#pragma once

#include <mp/runtime/signature.h>

namespace mp::windows {
HMODULE find_mapped_image(const mp_mapped_image_key& key);
}
