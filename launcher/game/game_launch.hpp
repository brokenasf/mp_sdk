#pragma once

#include <atomic>
#include <filesystem>
#include <functional>
#include <string>
#include <vector>

namespace game_launch {

struct game {
    std::string name;
    std::string adapter;
};

std::vector<game> catalog();
bool valid_address(const std::string& address);
enum class stage { downloading, starting, in_game };

void run(const std::filesystem::path& executable, const game& selected, const std::string& address,
         unsigned port, const std::string& nickname, const std::function<void(stage)>& report,
         const std::atomic_bool& closing);
// Local fixtures exercise the production catalog parser, staging and process
// handshake. This entry point cannot change the production download origin.
int run_test(const std::filesystem::path& catalog, const std::filesystem::path& executable,
             const std::string& address, unsigned port, bool cancel_staging = false);

}
