#include "custom.hpp"

namespace mp::wire {

namespace {
bool allows(Direction allowed, Direction actual) noexcept
{
    return allowed == Direction::both || allowed == actual;
}
}

PacketWriter pack_custom(const PacketRegistry& registry, Direction direction,
                         std::uint16_t id, const std::any& value, bool trace)
{
    PacketWriter writer(trace);
    const auto* entry = registry.find(id);
    if (!writer.u16(id, "kind") || !entry || !allows(entry->direction, direction) || !entry->encode(writer, value)) {
        if (!trace) return {};
        writer.discard();
    }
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
