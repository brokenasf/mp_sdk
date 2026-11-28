#pragma once

#include "platform/cancellation.hpp"
#include <filesystem>
#include <functional>
#include <string>
#include <vector>

namespace game_launch {

struct game {
    std::string name;
    std::string adapter;
};

std::vector<game> catalog(const cancellation::event& stop);
bool valid_address(const std::string& address);
enum class stage { downloading, starting, running };

void run(const std::filesystem::path& executable, const game& selected, const std::string& address,
         unsigned port, const std::string& nickname, const std::function<void(stage)>& report,
         const cancellation::event& stop);
enum class test_cancellation { none, staging, startup, loaded };
// Local fixtures exercise the production catalog parser, package staging and process
// loading. This entry point cannot change the production download origin.
std::vector<game> catalog_local(const std::filesystem::path& path, const cancellation::event& stop);
void run_local(const std::filesystem::path& catalog, const std::filesystem::path& executable,
               const game& selected, const std::string& address, unsigned port, const std::string& nickname,
               const std::function<void(stage)>& report, const cancellation::event& stop);
int run_test(const std::filesystem::path& catalog, const std::filesystem::path& executable,
             const std::string& address, unsigned port, const std::string& nickname, test_cancellation cancel);

}
