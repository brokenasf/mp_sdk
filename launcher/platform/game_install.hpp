#pragma once
#include <cstdint>
#include <filesystem>
#include <functional>
#include <stdexcept>
#include <string>

namespace game_install {
	inline constexpr char game_package[] = "game";
	inline constexpr char multiplayer_package[] = "multiplayer";
	using progress = std::function<void(const char* package, const char* stage, std::uint64_t done, std::uint64_t total)>;

	struct path_conflict : std::runtime_error {
		explicit path_conflict(const std::string& path) : std::runtime_error(path) {}
	};

	struct manifest_error : std::runtime_error {
		using std::runtime_error::runtime_error;
	};

	inline const std::filesystem::path executable = L"Gameface/Binaries/Win64/SanAndreas.exe";
	void repair(const std::filesystem::path& root, const std::string& game_url,
		const std::string& multiplayer_url, const std::filesystem::path& cache_directory,
		bool full_check, const progress& report);
}
