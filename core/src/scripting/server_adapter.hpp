#pragma once

#include "scripting/script_host.hpp"

#include <filesystem>
#include <memory>

namespace mp::script {

class ServerAdapter {
public:
    ServerAdapter();
    ~ServerAdapter();
    bool load(const std::filesystem::path&, std::string& error);
    // Destroy ScriptHost and any copied bindings before calling reset().
    void reset() noexcept;
    const std::vector<AdapterFunction>& functions() const noexcept;
    bool supports(std::string_view capability) const;

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

}
