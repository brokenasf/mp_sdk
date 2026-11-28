#pragma once

#include <mp/runtime/signature.h>

#include <cstdint>

namespace gta6::scarlett_1_0_2_1 {
inline constexpr mp_signature run_slot_signature{
    "GTA VI Scarlett script slot",
    "56 57 48 83 EC 28 80 B9 9D 03 00 00 00 0F 85 9B 00 00 00",
    MP_SIGNATURE_FUNCTION,
    0
};

inline constexpr mp_mapped_image_key image_key{
    IMAGE_FILE_MACHINE_AMD64, 0x6AF783D4, 0x0B06D000, 0x056A1EC8
};

inline constexpr std::uintptr_t script_vtable = 0x06308290;
inline constexpr std::uintptr_t initial_load_latch = 0x092E0460;
inline constexpr std::uintptr_t loading_state = 0x07453ED0;
inline constexpr std::uintptr_t local_actor = 0x0AB56E38;
inline constexpr std::uintptr_t mode_context = 0x0AAE3B70;
inline constexpr std::uintptr_t mode_key_offset = 0x40;
inline constexpr std::uintptr_t mode_stage_offset = 0x7C;
inline constexpr std::uintptr_t bound_program_offset = 0x270;
inline constexpr std::uintptr_t slot_program_key_offset = 0x2B8;
inline constexpr std::uintptr_t slot_instance_offset = 0x348;
inline constexpr std::uintptr_t program_key_offset = 0x10;
inline constexpr std::uint32_t story000 = 0x5B5EEFFE;
inline constexpr std::uint32_t storyhubs = 0x074C5C69;
inline constexpr std::uint32_t loaded_story_stage = 7;
}
