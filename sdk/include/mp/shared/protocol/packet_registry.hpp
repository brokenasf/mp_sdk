#pragma once

#include <mp/shared/protocol/packet_reader.hpp>
#include <mp/shared/protocol/packet_writer.hpp>
#include <mp/shared/types/player_id.hpp>

#include <any>
#include <functional>
#include <map>
#include <optional>
#include <utility>

namespace mp {

enum class Direction { client_to_server, server_to_client, both };
inline constexpr std::uint16_t first_custom_packet = 1024;

class PacketRegistry {
public:
    struct Entry {
        Direction direction;
        std::function<bool(PacketWriter&, const std::any&)> encode;
        std::function<std::optional<std::any>(PacketReader&)> decode;
        std::function<void(PlayerId, const std::any&)> handle;
    };

    // A session owns its registry by value. Register entries before constructing the session.
    template<class T>
    bool add(std::uint16_t id, Direction direction,
             std::function<bool(PacketWriter&, const T&)> encode,
             std::function<bool(PacketReader&, T&)> decode,
             std::function<void(PlayerId, const T&)> handle)
    {
        if (id < first_custom_packet || !encode || !decode || !handle) return false;

        return entries_.emplace(id, Entry{
            direction,
            [encode = std::move(encode)](PacketWriter& writer, const std::any& value) {
                const auto* typed = std::any_cast<T>(&value);
                return typed && encode(writer, *typed);
            },
            [decode = std::move(decode)](PacketReader& reader) -> std::optional<std::any> {
                T value{};
                if (!decode(reader, value) || !reader.done()) return std::nullopt;
                return std::any(std::move(value));
            },
            [handle = std::move(handle)](PlayerId player, const std::any& value) {
                handle(player, std::any_cast<const T&>(value));
            }
        }).second;
    }

    const Entry* find(std::uint16_t id) const noexcept;

private:
    std::map<std::uint16_t, Entry> entries_;
};

}
