#pragma once

#include <mp/shared/protocol/packet_registry.hpp>

namespace mp::wire {

PacketWriter pack_custom(const PacketRegistry& registry, Direction direction,
                         std::uint16_t id, const std::any& value, bool trace = false);
bool dispatch_custom(const PacketRegistry& registry, Direction direction,
                     std::uint16_t id, PlayerId player, PacketReader& reader);

}
