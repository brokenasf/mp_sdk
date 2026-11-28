#include "game/game_launch.hpp"

#include "app/log.hpp"
#include "game/game_process.hpp"
#include "platform/download.hpp"
#include "platform/wide_text.hpp"

#include <mp/adapter/windows_launch.hpp>
#include <mp/shared/types/ipv4.hpp>
#include <mp/shared/types/limits.hpp>

#include <objbase.h>
#include <algorithm>
#include <array>
#include <cwchar>
#include <iterator>
#include <memory>
#include <fstream>
#include <set>
#include <string_view>
#include <nlohmann/json.hpp>

namespace game_launch {
namespace {

constexpr char catalog_url[] = "https://s3.orvex.download/games/catalog.json";
constexpr std::size_t max_catalog_bytes = 256 * 1024;
constexpr std::uint64_t max_library_bytes = 128 * 1024 * 1024;

std::wstring unique_name()
{
    GUID guid{};
    wchar_t name[40]{};
    if (FAILED(CoCreateGuid(&guid)) || !StringFromGUID2(guid, name, static_cast<int>(std::size(name))))
        throw std::runtime_error("create_process");
    return name;
}

struct staging {
    std::filesystem::path directory = std::filesystem::temp_directory_path() / (L"mp-adapter-" + unique_name());
    staging()
    {
        if (!std::filesystem::create_directory(directory)) throw std::runtime_error("download_failed");
    }
    ~staging()
    {
        std::error_code error;
        std::filesystem::remove_all(directory, error);
    }
};

bool valid_adapter(std::string_view path)
{
    if (path.size() <= 4 || path.size() > 240 || path.substr(path.size() - 4) != ".dll") return false;
    while (!path.empty()) {
        const auto slash = path.find('/');
        const auto component = path.substr(0, slash);
        if (component.empty() || component.front() == '.' || component.back() == '.' ||
            component.find_first_not_of("ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789-_.") !=
                std::string_view::npos) return false;
        if (slash == std::string_view::npos) return true;
        path.remove_prefix(slash + 1);
    }
    return false;
}

std::vector<game> parse_catalog(const std::string& body)
{
    const auto json = nlohmann::json::parse(body, nullptr, false);
    if (!json.is_array()) throw std::runtime_error("catalog_invalid");
    std::vector<game> result;
    std::set<std::string> names;
    for (const auto& entry : json) {
        if (!entry.is_object() || !entry.contains("name") || !entry["name"].is_string() ||
            !entry.contains("adapter") || !entry["adapter"].is_string())
            throw std::runtime_error("catalog_invalid");
        game item{entry["name"].get<std::string>(), entry["adapter"].get<std::string>()};
        if (const auto method = entry.find("launch"); method != entry.end()) {
            if (*method != "inject") throw std::runtime_error("catalog_invalid");
        }
        if (item.name.empty() || item.name.size() > 128 ||
            item.name.find_first_of("\r\n\t") != std::string::npos ||
            item.name.find('\0') != std::string::npos || !valid_adapter(item.adapter) ||
            !names.insert(item.name).second) throw std::runtime_error("catalog_invalid");
        result.push_back(std::move(item));
    }
    return result;
}

std::wstring launch_environment(const std::string& address, unsigned port, const std::string& nickname)
{
    const auto wide_nickname = text::to_wide(nickname);
    if (wide_nickname.empty() || nickname.size() > mp::max_nickname_bytes ||
        nickname.find('\0') != std::string::npos) throw std::runtime_error("bad_nickname");

    const std::unique_ptr<wchar_t, decltype(&FreeEnvironmentStringsW)> inherited(
        GetEnvironmentStringsW(), FreeEnvironmentStringsW);
    if (!inherited) throw std::runtime_error("create_process");

    const std::wstring_view names[] = {mp::adapter_address_env, mp::adapter_port_env, mp::adapter_nickname_env};
    const auto is_launch_setting = [&](std::wstring_view entry) {
        const auto separator = entry.find(L'=');
        return std::any_of(std::begin(names), std::end(names), [&](std::wstring_view name) {
            return separator == name.size() &&
                CompareStringOrdinal(entry.data(), static_cast<int>(separator), name.data(),
                                     static_cast<int>(name.size()), TRUE) == CSTR_EQUAL;
        });
    };

    std::vector<std::wstring> entries;
    for (auto entry = inherited.get(); *entry; entry += std::wcslen(entry) + 1)
        if (!is_launch_setting(entry)) entries.emplace_back(entry);
    entries.push_back(std::wstring(names[0]) + L"=" + text::to_wide(address));
    entries.push_back(std::wstring(names[1]) + L"=" + std::to_wstring(port));
    entries.push_back(std::wstring(names[2]) + L"=" + wide_nickname);
    std::sort(entries.begin(), entries.end(), [](const auto& left, const auto& right) {
        return CompareStringOrdinal(left.c_str(), -1, right.c_str(), -1, TRUE) == CSTR_LESS_THAN;
    });

    std::wstring block;
    for (const auto& entry : entries) {
        block += entry;
        block += L'\0';
    }
    block += L'\0';
    return block;
}

struct launch_libraries {
    std::filesystem::path runtime;
    std::filesystem::path client;
    std::filesystem::path adapter;
};

void start_process(const std::filesystem::path& executable, const launch_libraries& libraries,
                   const std::string& address, unsigned port, const std::string& nickname,
                   const std::function<void(stage)>& report, const cancellation::event& stop)
{
    auto environment = launch_environment(address, port, nickname);
    stop.throw_if_signaled();
    game_process::c_process child;
    if (!child.create(executable, environment.data())) throw std::runtime_error("create_process");
    const auto process = child.handle();
    constexpr DWORD load_timeout_ms = 15000;
    const auto deadline = GetTickCount64() + load_timeout_ms;
    report(stage::starting);
    const auto load = [&](const std::filesystem::path& dll, const char* failure) {
        stop.throw_if_signaled();
        if (child.load_library(dll, stop.handle(), deadline)) return;
        stop.throw_if_signaled();
        if (WaitForSingleObject(process, 0) == WAIT_OBJECT_0) throw std::runtime_error("game_exited");
        throw std::runtime_error(GetTickCount64() >= deadline ? "launch_timeout" : failure);
    };
    load(libraries.runtime, "sdk_load_failed");
    load(libraries.client, "sdk_load_failed");
    load(libraries.adapter, "adapter_load_failed");

    child.keep_running();
    report(stage::running);
    if (WaitForSingleObject(process, INFINITE) != WAIT_OBJECT_0) throw std::runtime_error("create_process");
    DWORD exit_code{};
    if (!GetExitCodeProcess(process, &exit_code) || exit_code != 0)
        throw std::runtime_error("game_exited");
}

using sink = std::function<void(const char*, std::size_t)>;

using library_source = std::function<void(const std::wstring&, const char*, const sink&)>;

void stage_library(const std::filesystem::path& target, const std::wstring& source, const char* missing,
                   const library_source& read, const cancellation::event& stop)
{
    stop.throw_if_signaled();
    auto temporary = target;
    temporary.replace_extension(L".part");
    std::ofstream output(temporary, std::ios::binary);
    if (!output) throw std::runtime_error("download_failed");
    std::uint64_t received = 0;
    read(source, missing, [&](const char* bytes, std::size_t size) {
        stop.throw_if_signaled();
        if (size > max_library_bytes - received || !output.write(bytes, static_cast<std::streamsize>(size)))
            throw std::runtime_error("download_failed");
        received += size;
    });
    output.close();
    stop.throw_if_signaled();
    if (!output || !received) throw std::runtime_error("download_failed");
    std::filesystem::rename(temporary, target);
}

void stage_and_run(const std::filesystem::path& executable, const game& selected,
                   const std::string& address, unsigned port, const std::string& nickname,
                   const std::function<void(stage)>& report, const library_source& read,
                   const cancellation::event& stop)
{
    stop.throw_if_signaled();
    if (!executable.is_absolute() || !std::filesystem::is_regular_file(executable))
        throw std::runtime_error("no_game");
    if (!valid_adapter(selected.adapter)) throw std::runtime_error("catalog_invalid");
    if (!valid_address(address) || port == 0 || port > 65535) throw std::runtime_error("bad_endpoint");

    DWORD type{};
    if (!GetBinaryTypeW(executable.c_str(), &type) || (type != SCS_32BIT_BINARY && type != SCS_64BIT_BINARY))
        throw std::runtime_error("no_game");
    const bool is_x86 = type == SCS_32BIT_BINARY;
    const std::wstring client = is_x86 ? L"mp_client_x86.dll" : L"mp_client_x64.dll";
    const std::wstring runtime = is_x86 ? L"mp_game_x86.dll" : L"mp_game_x64.dll";

    report(stage::downloading);
    const staging files;
    const launch_libraries libraries{files.directory / L"mp_game.dll", files.directory / client,
                                     files.directory / L"adapter.dll"};
    stage_library(libraries.adapter, text::to_wide(selected.adapter), "adapter_missing", read, stop);
    stage_library(libraries.runtime, runtime, "sdk_missing", read, stop);
    stage_library(libraries.client, client, "sdk_missing", read, stop);
    start_process(executable, libraries, address, port, nickname, report, stop);
}

void local_read(const std::filesystem::path& path, const char* missing, const sink& consume)
{
    std::ifstream input(path, std::ios::binary);
    if (!input) throw std::runtime_error(missing);
    std::array<char, download::block_size> bytes;
    while (input.read(bytes.data(), static_cast<std::streamsize>(bytes.size())) || input.gcount())
        consume(bytes.data(), static_cast<std::size_t>(input.gcount()));
    if (input.bad()) throw std::runtime_error(missing);
}

std::vector<game> read_catalog(const std::function<void(const sink&)>& read, const cancellation::event& stop)
{
    stop.throw_if_signaled();
    std::string body;
    read([&](const char* bytes, std::size_t size) {
        stop.throw_if_signaled();
        if (size > max_catalog_bytes - body.size()) throw std::runtime_error("catalog_invalid");
        body.append(bytes, size);
    });
    return parse_catalog(body);
}

void stage_local(const std::filesystem::path& path, const std::filesystem::path& executable,
                 const game& selected, const std::string& address, unsigned port, const std::string& nickname,
                 const std::function<void(stage)>& report, const cancellation::event& stop, bool cancel_staging)
{
    stage_and_run(executable, selected, address, port, nickname, report,
        [&](const std::wstring& filename, const char* missing, const sink& consume) {
            local_read(path.parent_path() / filename, missing, [&](const char* bytes, std::size_t size) {
                consume(bytes, size);
                if (cancel_staging) stop.signal();
            });
        }, stop);
}

}

bool valid_address(const std::string& address)
{
    return mp::is_ipv4_address(address);
}

std::vector<game> catalog(const cancellation::event& stop)
{
    return read_catalog([&](const sink& consume) {
        const download::source source(catalog_url, 5000);
        source.get(source.manifest_path, "catalog_unavailable", stop, consume);
    }, stop);
}

void run(const std::filesystem::path& executable, const game& selected, const std::string& address,
         unsigned port, const std::string& nickname, const std::function<void(stage)>& report,
         const cancellation::event& stop)
{
    const download::source source(catalog_url);
    stage_and_run(executable, selected, address, port, nickname, report,
        [&](const std::wstring& filename, const char* missing, const sink& consume) {
            source.get(source.base_path + filename, missing, stop, consume);
        }, stop);
}

std::vector<game> catalog_local(const std::filesystem::path& path, const cancellation::event& stop)
{
    return read_catalog([&](const sink& consume) { local_read(path, "catalog_unavailable", consume); }, stop);
}

void run_local(const std::filesystem::path& catalog, const std::filesystem::path& executable,
               const game& selected, const std::string& address, unsigned port, const std::string& nickname,
               const std::function<void(stage)>& report, const cancellation::event& stop)
{
    stage_local(catalog, executable, selected, address, port, nickname, report, stop, false);
}

int run_test(const std::filesystem::path& path, const std::filesystem::path& executable,
             const std::string& address, unsigned port, const std::string& nickname, test_cancellation cancel)
{
    int result = 0;
    try {
        const cancellation::event stop;
        const auto games = catalog_local(path, stop);
        if (games.size() != 1) throw std::runtime_error("catalog_invalid");
        stage_local(path, executable, games.front(), address, port, nickname, [&](stage current) {
            if ((cancel == test_cancellation::startup && current == stage::starting) ||
                (cancel == test_cancellation::loaded && current == stage::running)) stop.signal();
        }, stop, cancel == test_cancellation::staging);
        if (cancel == test_cancellation::loaded && !stop.signaled()) return 15;
    } catch (const std::exception& error) {
        const std::string_view message(error.what());
        if (message == "catalog_invalid" || message == "catalog_unavailable") result = 10;
        else if (message == "adapter_missing") result = 11;
        else if (message == "adapter_load_failed") result = 12;
        else if (message == "game_exited") result = 13;
        else if (message == "launch_timeout") result = 14;
        else if (message == "launch_cancelled") result = 16;
        else if (message == "sdk_missing") result = 17;
        else if (message == "sdk_load_failed") result = 18;
        else result = 15;
        launcher_log::write("ERROR", error.what());
    }
    return result;
}

}
