#pragma once

#include <mp/shared/protocol/packet_reader.hpp>
#include <mp/shared/protocol/packet_writer.hpp>

namespace mp::wire {

template<class T>
PacketWriter pack(const T& value)
{
    PacketWriter writer;
    writer.u16(static_cast<std::uint16_t>(T::kind));
    if (!encode(writer, value)) return {};
    return writer;
}

template<class T>
bool unpack(PacketReader& reader, T& value)
{
    return decode(reader, value) && reader.done();
}

}
