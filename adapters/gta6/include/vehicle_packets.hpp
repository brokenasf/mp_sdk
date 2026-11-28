#pragma once

#include <mp/shared/protocol/packet_registry.hpp>
#include <mp/shared/types/entity.hpp>

#include <type_traits>

namespace gta6 {

enum Packet : std::uint16_t {
    ready = mp::first_custom_packet,
    vehicle,
    seat_request,
    seats,
    driver_state,
};

inline constexpr std::uint16_t protocol_version = 1;
inline constexpr std::size_t seat_limit = 8;

struct Ready {
    std::uint16_t version{protocol_version};
};

struct Vehicle {
    mp::EntityId entity{};
    std::uint32_t model_low{};
    std::uint32_t model_high{};
    std::uint8_t seat_count{};
};

struct SeatRequest {
    mp::EntityId entity{};
    std::uint32_t request{};
    std::uint8_t seat{};
    std::uint8_t enter{};
};

struct Seats {
    mp::EntityId entity{};
    std::uint32_t revision{};
    std::uint32_t driver_generation{};
    mp::PlayerId requester{};
    std::uint32_t request{};
    std::uint8_t accepted{};
    std::uint8_t seat_count{};
    std::array<mp::PlayerId, seat_limit> occupants{};
};

struct DriverState {
    mp::EntityId entity{};
    std::uint32_t generation{};
    std::uint32_t sequence{};
    mp::EntityState state{};
};

template<class Stream, class T>
bool fields(Stream& stream, T&& message)
{
    if constexpr (std::is_same_v<std::decay_t<T>, Ready>) {
        return stream.u16(message.version, "version");
    } else if constexpr (std::is_same_v<std::decay_t<T>, Vehicle>) {
        return stream.u32(message.entity, "entity") && stream.u32(message.model_low, "modelLow") &&
            stream.u32(message.model_high, "modelHigh") && stream.u8(message.seat_count, "seatCount") &&
            message.entity && message.seat_count && message.seat_count <= seat_limit;
    } else if constexpr (std::is_same_v<std::decay_t<T>, SeatRequest>) {
        return stream.u32(message.entity, "entity") && stream.u32(message.request, "request") &&
            stream.u8(message.seat, "seat") && stream.u8(message.enter, "enter") &&
            message.entity && message.request && message.seat < seat_limit && message.enter <= 1;
    } else if constexpr (std::is_same_v<std::decay_t<T>, Seats>) {
        if (!stream.u32(message.entity, "entity") || !stream.u32(message.revision, "revision") ||
            !stream.u32(message.driver_generation, "driverGeneration") ||
            !stream.u32(message.requester, "requester") || !stream.u32(message.request, "request") ||
            !stream.u8(message.accepted, "accepted") || !stream.u8(message.seat_count, "seatCount") ||
            message.accepted > 1 || message.seat_count > seat_limit ||
            (!message.seat_count && (message.accepted || !message.requester || !message.request))) return false;
        for (std::size_t i = 0; i < message.seat_count; ++i)
            if (!stream.u32(message.occupants[i], "occupant")) return false;
        return message.entity != 0;
    } else {
        static_assert(std::is_same_v<std::decay_t<T>, DriverState>);
        if (!stream.u32(message.entity, "entity") || !stream.u32(message.generation, "generation") ||
            !stream.u32(message.sequence, "sequence")) return false;
        for (auto& value : message.state.position) if (!stream.f32(value, "position")) return false;
        for (auto& value : message.state.rotation) if (!stream.f32(value, "rotation")) return false;
        for (auto& value : message.state.velocity) if (!stream.f32(value, "velocity")) return false;
        return message.entity && message.generation && message.sequence;
    }
}

template<class T, class Handler>
bool add_packet(mp::PacketRegistry& registry, Packet id, mp::Direction direction, Handler handler)
{
    return registry.add<T>(id, direction,
        [](mp::PacketWriter& writer, const T& message) { return fields(writer, message); },
        [](mp::PacketReader& reader, T& message) { return fields(reader, message); },
        std::move(handler));
}

}
