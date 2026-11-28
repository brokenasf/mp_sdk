#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>

namespace mp {

class PacketReader {
public:
    PacketReader(const std::uint8_t* data, std::size_t size, bool trace = false) noexcept
        : data_(data), size_(size), tracing_(trace) {}
    bool u8(std::uint8_t& value, std::string_view name = {});
    bool u16(std::uint16_t& value, std::string_view name = {});
    bool u32(std::uint32_t& value, std::string_view name = {});
    bool f32(float& value, std::string_view name = {});
    bool utf8(std::string& value, std::size_t limit, std::string_view name = {});
    bool raw(std::string& value, std::size_t count, std::string_view name = {});
    std::string_view trace() const noexcept { return trace_; }
    bool done() const noexcept { return valid_ && offset_ == size_; }

private:
    bool integer(std::uint32_t& value, std::size_t count);
    bool field(std::size_t offset, std::string_view type, std::string_view name, double value, bool valid);
    const std::uint8_t* data_;
    std::size_t size_;
    std::size_t offset_ = 0;
    bool valid_ = true;
    bool tracing_;
    std::string trace_;
};

}
