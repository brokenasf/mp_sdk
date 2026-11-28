#pragma once
#include <cstdint>
#include <functional>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>

namespace launcher_update {
	using progress = std::function<void(std::uint64_t, std::uint64_t)>;

	struct check_unavailable : std::runtime_error {
		explicit check_unavailable(unsigned long code) : std::runtime_error(std::to_string(code)) {}
	};

	std::optional<int> run_helper(std::wstring_view arguments);
	bool finish_restart(std::wstring_view arguments);
	std::string stage(const std::string& manifest_url, const progress& report);
	bool start_helper(const std::string& hash);
}
