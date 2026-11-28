#pragma once

#include "protocol/messages/resource.hpp"

#include <mp/shared/types/script_api.hpp>

#include <condition_variable>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <future>
#include <memory>
#include <mutex>
#include <optional>
#include <queue>
#include <string>
#include <string_view>
#include <thread>
#include <type_traits>
#include <utility>
#include <vector>

namespace mp::resource {

inline constexpr std::uint32_t api_version = script_api_version;
inline constexpr std::uint32_t max_resources = 64;
inline constexpr std::uint32_t max_files = wire::resource_max_files;
inline constexpr std::uint32_t max_file_bytes = wire::resource_file_bytes;
inline constexpr std::uint32_t max_publication_bytes = wire::resource_publication_bytes;
inline constexpr std::uint32_t max_catalog_bytes = wire::resource_catalog_bytes;

struct Config {
    std::filesystem::path root;
    std::vector<std::string> resources;
    std::filesystem::path server_adapter;
};

struct Dependency {
    std::string name;
    std::string version;
};

struct Source {
    std::string name;
    std::string text;
};

struct File {
    std::string path;
    std::string sha256;
    std::uint32_t size{};
};

struct ClientResource {
    std::string name;
    std::string version;
    std::vector<Dependency> dependencies;
    std::vector<std::string> capabilities;
    // Indices into Catalog::files. Files are published per resource and use resource-relative paths.
    std::vector<std::uint32_t> files;
    std::vector<std::uint32_t> entry_points;
};

struct Catalog {
    std::vector<ClientResource> resources;
    std::vector<File> files;
};

struct ServerResource {
    std::string name;
    std::string version;
    std::vector<Dependency> dependencies;
    std::vector<std::string> permissions;
    std::vector<std::string> capabilities;
    std::vector<Source> scripts;
};

struct Plan {
    std::vector<ServerResource> resources;
    // Corresponding files/bytes have the same index. Treat this snapshot as immutable once published.
    Catalog catalog;
    std::string catalog_bytes;
    std::vector<std::string> files;
};

// Paths in configuration are relative to the configuration's directory.
Config read_config(const std::filesystem::path& path);
Plan read_plan(const Config& config);
Catalog parse_catalog(std::string_view bytes);

// The endpoint must use the SDK's canonical numeric IPv4 form.
class Cache {
public:
    Cache(std::filesystem::path root, std::string_view address, std::uint16_t port);
    // Verifies content. Missing or changed bytes return nullopt; path and I/O failures throw.
    std::optional<std::string> read(const File& file) const;
    // Validates before publishing. A verified hit does not create or modify any files.
    void store(const File& file, std::string_view bytes) const;

private:
    std::filesystem::path root_;
    std::filesystem::path host_;
};

// Single bounded I/O worker. Discard futures on session reset and capture inputs by value.
// An in-flight task can finish after its future is discarded. Publish results on the owner thread.
class Worker {
public:
    Worker();
    ~Worker();
    Worker(const Worker&) = delete;
    Worker& operator=(const Worker&) = delete;

    template<class F>
    auto submit(F&& work) -> std::future<std::invoke_result_t<F>> {
        auto task = std::make_shared<std::packaged_task<std::invoke_result_t<F>()>>(std::forward<F>(work));
        auto result = task->get_future();
        if (!enqueue([task] { (*task)(); })) return {};
        return result;
    }

private:
    bool enqueue(std::function<void()> work);
    void run();

    std::mutex mutex_;
    std::condition_variable ready_;
    std::queue<std::function<void()>> work_;
    bool stopping_{};
    std::thread thread_;
};

} // namespace mp::resource
