#pragma once

#include <mp/shared/protocol/packet_reader.hpp>
#include <mp/shared/protocol/packet_writer.hpp>

namespace mp::wire {

template<class T>
PacketWriter pack(const T& value, bool trace = false)
{
    PacketWriter writer(trace);
    writer.u16(static_cast<std::uint16_t>(T::kind), "kind");
    if (!encode(writer, value)) {
        if (!trace) return {};
        writer.discard();
    }
    return writer;
}

template<class T>
bool unpack(PacketReader& reader, T& value)
{
    return decode(reader, value) && reader.done();
}

}
