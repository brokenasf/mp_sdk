#pragma once

#include "platform/cancellation.hpp"
#include <filesystem>
#include <functional>
#include <string>
#include <vector>

namespace game_launch {

enum class launch_method { direct, inject };

struct game {
    std::string name;
    std::string adapter;
    launch_method method = launch_method::direct;
};

std::vector<game> catalog(const cancellation::event& stop);
bool valid_address(const std::string& address);
enum class stage { downloading, starting, in_game };

void run(const std::filesystem::path& executable, const game& selected, const std::string& address,
         unsigned port, const std::string& nickname, const std::function<void(stage)>& report,
         const cancellation::event& stop);
enum class test_cancellation { none, staging, startup, ready };
// Local fixtures exercise the production catalog parser, staging and process
// handshake. This entry point cannot change the production download origin.
std::vector<game> catalog_local(const std::filesystem::path& path, const cancellation::event& stop);
void run_local(const std::filesystem::path& catalog, const std::filesystem::path& executable,
               const game& selected, const std::string& address, unsigned port, const std::string& nickname,
               const std::function<void(stage)>& report, const cancellation::event& stop);
int run_test(const std::filesystem::path& catalog, const std::filesystem::path& executable,
             const std::string& address, unsigned port, test_cancellation cancel);

}
