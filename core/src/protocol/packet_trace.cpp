#include "packet_trace.hpp"

#include "packet_kind.hpp"
#include "platform/windows/diagnostics/log.hpp"
#include <mp/shared/protocol/packet_registry.hpp>

#include <charconv>

namespace mp::wire {
namespace {

std::string_view kind_name(std::uint16_t id)
{
    switch (static_cast<Kind>(id)) {
    case Kind::hello: return "hello";
    case Kind::welcome: return "welcome";
    case Kind::rejection: return "rejection";
    case Kind::movement: return "movement";
    case Kind::chat_request: return "chat_request";
    case Kind::chat_message: return "chat_message";
    case Kind::visibility: return "visibility";
    case Kind::snapshot: return "snapshot";
    case Kind::world_changed: return "world_changed";
    case Kind::input_batch: return "input_batch";
    case Kind::input_state: return "input_state";
    case Kind::baseline_control: return "baseline_control";
    case Kind::chat_result: return "chat_result";
    case Kind::resource_catalog_chunk: return "resource_catalog_chunk";
    case Kind::resource_file_request: return "resource_file_request";
    case Kind::resource_file_chunk: return "resource_file_chunk";
    case Kind::resource_ready: return "resource_ready";
    case Kind::script_event: return "script_event";
    case Kind::resource_initial_world: return "resource_initial_world";
    }
    return id >= first_custom_packet ? "custom" : "unknown";
}

std::string_view channel_name(Channel channel)
{
    switch (channel) {
    case Channel::control: return "control";
    case Channel::chat: return "chat";
    case Channel::state: return "state";
    case Channel::resources: return "resources";
    default: return "unknown";
    }
}

}

void trace_field(std::string& trace, std::size_t offset, std::string_view type,
                 std::string_view name, double value, bool valid) noexcept
{
    try {
        if (!trace.empty()) trace.push_back('\n');
        if (!name.empty()) trace.append(name.substr(0, 64)).push_back(':');
        trace.append(type).push_back('@');
        trace.append(std::to_string(offset)).push_back('=');
        if (valid) {
            char number[64];
            const auto result = type == "f32"
                ? std::to_chars(number, number + sizeof(number), static_cast<float>(value), std::chars_format::general)
                : std::to_chars(number, number + sizeof(number), static_cast<std::uint64_t>(value));
            trace.append(number, result.ptr);
        } else {
            trace.append("invalid");
        }
    } catch (...) {
        // Diagnostics must not affect encoding or decoding.
    }
}

void trace_packet(Log* log, std::string_view direction, Channel channel, std::size_t peer,
                  const std::uint8_t* data, std::size_t size, std::string_view fields,
                  std::string_view outcome, std::uint16_t fallback_kind) noexcept
{
    if (!log) return;
    try {
        const auto id = size < 2 ? fallback_kind :
            static_cast<std::uint16_t>(data[0] | (static_cast<unsigned>(data[1]) << 8));
        std::string header(direction);
        header.append(" ").append(kind_name(id)).append(" id=").append(std::to_string(id));
        header.append(" channel=").append(channel_name(channel)).append(" peer=").append(std::to_string(peer));
        header.append(" bytes=").append(std::to_string(size)).append(" ").append(outcome);
        if (fields.empty()) {
            log->write("packet", header);
            return;
        }
        constexpr std::size_t batch_bytes = 1500;
        std::string batch;
        while (!fields.empty()) {
            const auto end = fields.find('\n');
            const auto field = fields.substr(0, end);
            if (!batch.empty() && batch.size() + field.size() + 1 > batch_bytes) {
                log->write("packet", header, batch);
                batch.clear();
            }
            if (!batch.empty()) batch.push_back(' ');
            batch.append(field);
            fields.remove_prefix(end == std::string_view::npos ? fields.size() : end + 1);
        }
        log->write("packet", header, batch);
    } catch (...) {
    }
}

}
