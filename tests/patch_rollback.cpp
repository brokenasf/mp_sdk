#include "check.hpp"

#include "memory/windows/patch.hpp"
#include <mp/runtime/patch.h>

namespace {

volatile uint8_t fixture[] = {19, 37};

}

int main()
{
    mp::windows::start_patches();
    const uint8_t before[] = {19, 37};
    const uint8_t after[] = {51, 73};
    const auto image = GetModuleHandleW(nullptr);
    const mp_native_patch patches[] = {
        {const_cast<uint8_t*>(&fixture[0]), &before[0], &after[0], 1},
        {const_cast<uint8_t*>(&fixture[1]), &before[1], &after[1], 1}
    };
    mp::windows::fail_patch_after(1);
    CHECK(mp_apply_patch_group(1, image, patches, 2) == MP_RUNTIME_ERROR);
    CHECK(fixture[0] == before[0] && fixture[1] == before[1]);

    CHECK(mp_apply_patch_group(1, image, patches, 2) == MP_OK);
    CHECK(fixture[0] == after[0] && fixture[1] == after[1]);
    CHECK(mp::windows::stop_patches());
    CHECK(fixture[0] == before[0] && fixture[1] == before[1]);
}
