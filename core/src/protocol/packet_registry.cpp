#include <mp/shared/protocol/packet_registry.hpp>

namespace mp {

const PacketRegistry::Entry* PacketRegistry::find(std::uint16_t id) const noexcept
{
    const auto found = entries_.find(id);
    return found == entries_.end() ? nullptr : &found->second;
}

}
