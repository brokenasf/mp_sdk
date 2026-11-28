#include "mp_runtime.h"

#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <functional>
#include <iterator>
#include <limits>
#include <new>
#include <optional>
#include <psapi.h>
#include <vector>

namespace {
using pattern_bytes = std::vector<std::optional<uint8_t>>;

int hex(char c)
{
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    return -1;
}

bool parse_pattern(const char* p, pattern_bytes& bytes)
{
    while (*p) {
        if (*p == ' ') {
            ++p;
            continue;
        }
        if (*p == '?' && (p[1] == ' ' || !p[1])) {
            bytes.emplace_back(std::nullopt);
            ++p;
            continue;
        }
        const int high = hex(p[0]);
        const int low = high < 0 ? -1 : hex(p[1]);
        if (low < 0 || (p[2] != ' ' && p[2])) return false;
        bytes.emplace_back(static_cast<uint8_t>(high * 16 + low));
        p += 2;
    }
    return !bytes.empty() && bytes.front().has_value();
}

bool fits(size_t image_size, size_t offset, size_t length)
{
    return offset <= image_size && length <= image_size - offset;
}

bool allocation_contains(const uint8_t* base, size_t size)
{
    const auto first = reinterpret_cast<uintptr_t>(base);
    if (!size || size > (std::numeric_limits<uintptr_t>::max)() - first) return false;
    const auto end = first + size;
    for (auto cursor = first; cursor < end;) {
        MEMORY_BASIC_INFORMATION region{};
        if (!VirtualQuery(reinterpret_cast<const void*>(cursor), &region, sizeof(region)) ||
            region.AllocationBase != base || region.BaseAddress != reinterpret_cast<const void*>(cursor) ||
            !region.RegionSize) return false;
        if (region.RegionSize >= end - cursor) return true;
        cursor += region.RegionSize;
    }
    return false;
}

struct loaded_image {
    const uint8_t* base = nullptr;
    size_t size = 0;
    std::vector<IMAGE_SECTION_HEADER> sections;

    bool open(HMODULE module)
    {
        MODULEINFO info{};
        const bool loader_registered = K32GetModuleInformation(GetCurrentProcess(), module, &info, sizeof(info));
        if (loader_registered) {
            base = static_cast<const uint8_t*>(info.lpBaseOfDll);
            size = info.SizeOfImage;
        } else {
            // A host may map a PE into an allocation without using the Windows loader.
            MEMORY_BASIC_INFORMATION region{};
            if (!VirtualQuery(module, &region, sizeof(region)) || region.AllocationBase != module ||
                region.BaseAddress != module || region.State != MEM_COMMIT ||
                (region.Protect & (PAGE_GUARD | PAGE_NOACCESS))) return false;
            base = reinterpret_cast<const uint8_t*>(module);
            size = region.RegionSize;
        }

        IMAGE_DOS_HEADER dos{};
        IMAGE_NT_HEADERS nt{};
        if (!fits(size, 0, sizeof(dos)) || !mp_read_memory(base, &dos, sizeof(dos)) ||
            dos.e_magic != IMAGE_DOS_SIGNATURE || dos.e_lfanew < static_cast<LONG>(sizeof(dos))) return false;

        const auto nt_offset = static_cast<size_t>(dos.e_lfanew);
        if (!fits(size, nt_offset, sizeof(nt)) || !mp_read_memory(base + nt_offset, &nt, sizeof(nt)) ||
            nt.Signature != IMAGE_NT_SIGNATURE || nt.OptionalHeader.Magic != IMAGE_NT_OPTIONAL_HDR_MAGIC ||
            nt.FileHeader.SizeOfOptionalHeader < sizeof(nt.OptionalHeader)) return false;

        if (!loader_registered) {
            const size_t image_size = nt.OptionalHeader.SizeOfImage;
            if (!fits(image_size, nt_offset, sizeof(nt)) || !allocation_contains(base, image_size)) return false;
            size = image_size;
        }

        const size_t offset = nt_offset + offsetof(IMAGE_NT_HEADERS, OptionalHeader) +
                              nt.FileHeader.SizeOfOptionalHeader;
        const size_t length = sizeof(IMAGE_SECTION_HEADER) * nt.FileHeader.NumberOfSections;
        if (!length || !fits(size, offset, length)) return false;
        sections.resize(nt.FileHeader.NumberOfSections);
        return mp_read_memory(base + offset, sections.data(), length);
    }
};

// Adapted from the original resolver: search the longest fixed run, then match
// wildcard positions. The image supplied by the game stays loaded for the call.
mp_result find_unique(const loaded_image& image, const pattern_bytes& bytes, size_t& match)
{
    size_t anchor_offset = 0, anchor_size = 0, run = 0;
    for (size_t i = 0; i < bytes.size(); ++i) {
        run = bytes[i] ? run + 1 : 0;
        if (run > anchor_size) {
            anchor_size = run;
            anchor_offset = i + 1 - run;
        }
    }
    std::vector<uint8_t> anchor;
    anchor.reserve(anchor_size);
    for (size_t i = 0; i < anchor_size; ++i) anchor.push_back(*bytes[anchor_offset + i]);
    const std::boyer_moore_horspool_searcher search(anchor.begin(), anchor.end());

    bool found = false;
    std::vector<uint8_t> contents;
    for (const auto& section : image.sections) {
        const size_t offset = section.VirtualAddress;
        const size_t length = section.Misc.VirtualSize;
        if (!(section.Characteristics & IMAGE_SCN_MEM_EXECUTE) || length < bytes.size()) continue;
        if (!fits(image.size, offset, length)) return MP_RUNTIME_ERROR;
        contents.resize(length);
        if (!mp_read_memory(image.base + offset, contents.data(), length)) return MP_RUNTIME_ERROR;

        const auto first = contents.cbegin();
        const auto end = first + (length - bytes.size() + anchor_offset + anchor_size);
        for (auto pos = first + anchor_offset; (pos = std::search(pos, end, search)) != end; ++pos) {
            const auto start = pos - anchor_offset;
            if (!std::equal(bytes.begin(), bytes.end(), start,
                            [](auto expected, uint8_t actual) { return !expected || *expected == actual; }))
                continue;
            if (found) return MP_SIGNATURE_AMBIGUOUS;

            found = true;
            match = offset + static_cast<size_t>(start - first);
        }
    }
    return found ? MP_OK : MP_SIGNATURE_NOT_FOUND;
}

mp_result resolve(HMODULE module, const mp_signature& signature, void** address)
{
    if (!signature.pattern) return MP_INVALID_ARGUMENT;
    pattern_bytes pattern;
    if (!parse_pattern(signature.pattern, pattern)) return MP_INVALID_ARGUMENT;
    if (signature.kind == MP_SIGNATURE_RIP_RELATIVE) {
#ifdef _WIN64
        if (!fits(pattern.size(), signature.displacement_offset, sizeof(int32_t))) return MP_INVALID_ARGUMENT;
#else
        return MP_INVALID_ARGUMENT;
#endif
    } else if (signature.kind != MP_SIGNATURE_FUNCTION || signature.displacement_offset != 0) {
        return MP_INVALID_ARGUMENT;
    }

    loaded_image image;
    if (!image.open(module)) return MP_RUNTIME_ERROR;
    size_t match = 0;
    const auto result = find_unique(image, pattern, match);
    if (result != MP_OK) return result;

#ifdef _WIN64
    if (signature.kind == MP_SIGNATURE_RIP_RELATIVE) {
        const size_t operand = match + signature.displacement_offset;
        int32_t displacement = 0;
        if (!mp_read_memory(image.base + operand, &displacement, sizeof(displacement))) return MP_RUNTIME_ERROR;
        const auto target = static_cast<int64_t>(operand + sizeof(displacement)) + displacement;
        if (target < 0 || static_cast<uint64_t>(target) >= image.size) return MP_SIGNATURE_OUT_OF_RANGE;
        match = static_cast<size_t>(target);
    }
#endif

    *address = const_cast<uint8_t*>(image.base + match);
    return MP_OK;
}
}

mp_result MP_CALL mp_resolve_signature(HMODULE module, const mp_signature* signature, void** address)
{
    if (!address) return MP_INVALID_ARGUMENT;
    *address = nullptr;
    if (!module || !signature) return MP_INVALID_ARGUMENT;

    try {
        const auto result = resolve(module, *signature, address);
        if (result != MP_OK) {
            char line[256];
            _snprintf_s(line, _countof(line), _TRUNCATE, "signature %.150s: result=%d",
                        signature->name ? signature->name : "(unnamed)", result);
            mp_log(line);
        }
        return result;
    } catch (const std::bad_alloc&) {
        return MP_OUT_OF_MEMORY;
    }
}

mp_result MP_CALL mp_install_signature_hooks(uint64_t group, HMODULE module,
                                             const mp_signature_hook* hooks, uint32_t count)
{
    if (!module || !hooks || !count) return MP_INVALID_ARGUMENT;
    try {
        std::vector<mp_native_hook> resolved;
        resolved.reserve(count);
        for (uint32_t i = 0; i < count; ++i) {
            const auto& hook = hooks[i];
            if (hook.signature.kind != MP_SIGNATURE_FUNCTION) return MP_INVALID_ARGUMENT;
            void* target = nullptr;
            const auto result = mp_resolve_signature(module, &hook.signature, &target);
            if (result != MP_OK) return result;
            resolved.push_back({hook.signature.name, target, hook.detour, hook.original});
        }

        return mp_install_hook_group(group, resolved.data(), count);
    } catch (const std::bad_alloc&) {
        return MP_OUT_OF_MEMORY;
    }
}
