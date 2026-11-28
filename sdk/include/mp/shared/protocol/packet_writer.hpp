#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace mp {

class PacketWriter {
public:
    PacketWriter() = default;
    explicit PacketWriter(bool trace) : tracing_(trace) {}
    bool u8(std::uint8_t value, std::string_view name = {});
    bool u16(std::uint16_t value, std::string_view name = {});
    bool u32(std::uint32_t value, std::string_view name = {});
    bool f32(float value, std::string_view name = {});
    bool utf8(std::string_view value, std::size_t limit, std::string_view name = {});
    bool raw(std::string_view value, std::string_view name = {});
    std::string_view trace() const noexcept { return trace_; }
    std::uint16_t trace_kind() const noexcept { return trace_kind_; }
    void discard() noexcept { bytes_.clear(); valid_ = false; }
    bool valid() const noexcept { return valid_; }
    const std::vector<std::uint8_t>& bytes() const noexcept { return bytes_; }

private:
    bool integer(std::uint32_t value, std::size_t count);
    bool field(std::size_t offset, std::string_view type, std::string_view name, double value, bool valid);
    std::vector<std::uint8_t> bytes_;
    bool valid_ = true;
    bool tracing_{};
    std::uint16_t trace_kind_{};
    std::string trace_;
};

}
