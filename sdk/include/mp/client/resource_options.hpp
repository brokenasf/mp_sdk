#pragma once

#include <filesystem>
#include <functional>
#include <string>
#include <string_view>
#include <vector>

namespace mp {

struct ClientResourceOptions {
    // A nonempty root opts in to executing Lua from the explicitly selected server.
    // Connect to that server using its canonical numeric IPv4 address.
    std::filesystem::path cache_root;
    std::vector<std::string> capabilities;
    // Callbacks run on the session owner thread. Diagnostic text is borrowed for the call.
    std::function<void(std::string_view)> diagnostic;
    std::function<void()> ready;
};

}
