#pragma once

#include <cstdint>
#include <filesystem>
#include <optional>
#include <string>
#include <string_view>

namespace mp::resource::io {

[[noreturn]] void fail(const std::filesystem::path& path, std::string_view message);
bool exists(const std::filesystem::path& path, std::filesystem::file_type required);
std::string read_file(const std::filesystem::path& path, std::uint32_t limit);
std::string read_file(const std::filesystem::path& root, const std::filesystem::path& relative,
                      std::uint32_t limit, bool single_link = false);
std::string sha256(std::string_view bytes);
bool valid_digest(std::string_view digest);

} // namespace mp::resource::io
