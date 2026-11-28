#pragma once

#include "protocol/messages/resource_values.hpp"
#include "protocol/packet_kind.hpp"

#include <mp/shared/types/limits.hpp>

namespace mp {
class PacketReader;
class PacketWriter;
}

namespace mp::wire {

inline constexpr std::size_t resource_chunk_bytes = 960;
inline constexpr std::uint32_t resource_catalog_bytes = 512 * 1024;
inline constexpr std::uint32_t resource_file_bytes = 8 * 1024 * 1024;
inline constexpr std::uint32_t resource_publication_bytes = 32 * 1024 * 1024;
inline constexpr std::uint32_t resource_max_files = 1024;
static_assert(resource_chunk_bytes + 2 * sizeof(std::uint16_t) + 3 * sizeof(std::uint32_t) <= max_packet_bytes);

// Transfer packets share one reliable channel. Offsets refer to the immutable
// publication identified by generation. File indices are catalog-local.
struct ResourceCatalogChunk {
    static constexpr auto kind = Kind::resource_catalog_chunk;
    std::uint32_t generation{}, total_size{}, offset{};
    std::string bytes;
};

struct ResourceFileRequest {
    static constexpr auto kind = Kind::resource_file_request;
    std::uint32_t generation{}, index{};
};

struct ResourceFileChunk {
    static constexpr auto kind = Kind::resource_file_chunk;
    std::uint32_t generation{}, index{}, offset{};
    std::string bytes;
};

struct ResourceReady {
    static constexpr auto kind = Kind::resource_ready;
    std::uint32_t generation{};
};

struct ScriptEvent {
    static constexpr auto kind = Kind::script_event;
    std::uint32_t generation{};
    std::string resource, name;
    ScriptValues arguments;
};

// Sent on control after the initial world and visibility updates.
struct ResourceInitialWorld {
    static constexpr auto kind = Kind::resource_initial_world;
    std::uint32_t generation{}, world_generation{};
};

bool encode(PacketWriter&, const ResourceCatalogChunk&);
bool decode(PacketReader&, ResourceCatalogChunk&);
bool encode(PacketWriter&, const ResourceFileRequest&);
bool decode(PacketReader&, ResourceFileRequest&);
bool encode(PacketWriter&, const ResourceFileChunk&);
bool decode(PacketReader&, ResourceFileChunk&);
bool encode(PacketWriter&, const ResourceReady&);
bool decode(PacketReader&, ResourceReady&);
bool encode(PacketWriter&, const ScriptEvent&);
bool decode(PacketReader&, ScriptEvent&);
bool encode(PacketWriter&, const ResourceInitialWorld&);
bool decode(PacketReader&, ResourceInitialWorld&);

}
