#include "hook_story.hpp"
#include "../../memory/signatures/scarlett_1_0_2_1/story.hpp"

#include <mp/runtime/memory.h>

namespace {
using address = std::uintptr_t;
using sdk_run_slot_t = void (MP_CALL*)(void*, std::uint32_t);
using mp::memory::read;
using namespace gta6::scarlett_1_0_2_1;

constexpr std::uint64_t story_hook_group = 0x4754413653544F52;
HMODULE story_image{};
void* o_run_slot{};

bool world_loaded(address image) noexcept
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

bool skip_slot(void* context) noexcept
{
    if (!context) return false;
    const auto image = reinterpret_cast<address>(story_image);
    const auto slot = reinterpret_cast<address>(context);
    std::uint32_t key{}, instance{}, program_key{};
    address vtable{}, program{};
    return read(slot + slot_program_key_offset, key) && (key == story000 || key == storyhubs) &&
           read(slot, vtable) && vtable == image + script_vtable &&
           read(slot + slot_instance_offset, instance) && instance &&
           read(slot + bound_program_offset, program) && program &&
           read(program + program_key_offset, program_key) && program_key == key && world_loaded(image);
}

void MP_CALL h_run_slot(void* context, std::uint32_t flags)
{
    if (skip_slot(context)) return;
    reinterpret_cast<sdk_run_slot_t>(o_run_slot)(context, flags);
}

const mp_signature_hook story_hooks[]{
    {run_slot_signature, reinterpret_cast<void*>(&h_run_slot), &o_run_slot}
};
}

mp_result gta6::c_hook_story::hook()
{
    return mp_start_mapped_image_hooks(story_hook_group, &image_key, story_hooks, _countof(story_hooks), &story_image);
}

mp_result gta6::c_hook_story::shutdown()
{
    return mp_stop_mapped_image_hooks(story_hook_group);
}
