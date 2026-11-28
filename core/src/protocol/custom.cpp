#include "custom.hpp"

namespace mp::wire {

namespace {
bool allows(Direction allowed, Direction actual) noexcept
{
    return allowed == Direction::both || allowed == actual;
}
}

PacketWriter pack_custom(const PacketRegistry& registry, Direction direction,
                         std::uint16_t id, const std::any& value)
{
    PacketWriter writer;
    const auto* entry = registry.find(id);
    if (!entry || !allows(entry->direction, direction) ||
        !writer.u16(id) || !entry->encode(writer, value)) return {};
    return writer;
}

bool dispatch_custom(const PacketRegistry& registry, Direction direction,
                     std::uint16_t id, PlayerId player, PacketReader& reader)
{
    const auto* entry = registry.find(id);
    if (!entry || !allows(entry->direction, direction)) return false;
    const auto value = entry->decode(reader);
    if (!value) return false;
    entry->handle(player, *value);
    return true;
}

}
