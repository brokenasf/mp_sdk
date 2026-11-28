#include "game/game_launch.hpp"

#include "app/log.hpp"
#include "platform/download.hpp"
#include "platform/wide_text.hpp"

#include <mp/adapter/windows_launch.hpp>
#include <mp/shared/types/ipv4.hpp>

#include <objbase.h>
#include <fstream>
#include <set>
#include <string_view>
#include <nlohmann/json.hpp>

namespace game_launch {
namespace {

constexpr char catalog_url[] = "https://s3.orvex.download/games/catalogs.json";
constexpr std::size_t max_catalog_bytes = 256 * 1024;
constexpr std::uint64_t max_adapter_bytes = 128 * 1024 * 1024;

struct handle {
    HANDLE value;
    ~handle() { if (value) CloseHandle(value); }
};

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
        if (item.name.empty() || item.name.size() > 128 ||
            item.name.find_first_of("\r\n\t") != std::string::npos ||
            item.name.find('\0') != std::string::npos || !valid_adapter(item.adapter) ||
            !names.insert(item.name).second) throw std::runtime_error("catalog_invalid");
        result.push_back(std::move(item));
    }
    return result;
}

std::wstring quote(std::wstring_view arg)
{
    std::wstring result = L"\"";
    std::size_t slashes = 0;
    for (const wchar_t c : arg) {
        if (c == L'\\') {
            ++slashes;
            continue;
        }
        result.append(c == L'"' ? slashes * 2 + 1 : slashes, L'\\');
        slashes = 0;
        result += c;
    }
    result.append(slashes * 2, L'\\');
    result += L'"';
    return result;
}

void start_process(const std::filesystem::path& executable, const std::filesystem::path& adapter,
                   const std::string& address, unsigned port, const std::string& nickname,
                   const std::function<void(stage)>& report, const std::atomic_bool& closing)
{
    if (closing) throw std::runtime_error("launch_cancelled");
    const auto name = mp::adapter_ready_event_prefix + unique_name();
    SetLastError(ERROR_SUCCESS);
    const handle event{CreateEventW(nullptr, TRUE, FALSE, name.c_str())};
    if (!event.value || GetLastError() == ERROR_ALREADY_EXISTS) throw std::runtime_error("create_process");

    std::wstring command = quote(executable.native()) + L" " + quote(adapter.native()) +
        L" " + quote(text::to_wide(address)) + L" " + std::to_wstring(port) +
        L" " + quote(text::to_wide(nickname)) + L" --ready-event " + quote(name);
    STARTUPINFOW startup{};
    startup.cb = sizeof(startup);
    PROCESS_INFORMATION information{};
    report(stage::starting);
    if (!CreateProcessW(executable.c_str(), command.data(), nullptr, nullptr, FALSE, 0, nullptr,
                        executable.parent_path().c_str(), &startup, &information)) {
        launcher_log::error("CreateProcessW");
        throw std::runtime_error("create_process");
    }
    const handle process{information.hProcess}, thread{information.hThread};
    const HANDLE wait_handles[] = {event.value, process.value};
    constexpr DWORD ready_timeout_ms = 15000;
    constexpr DWORD poll_ms = 50;
    const auto started = GetTickCount64();
    DWORD status{};
    do {
        status = WaitForMultipleObjects(2, wait_handles, FALSE, poll_ms);
    } while (status == WAIT_TIMEOUT && !closing && GetTickCount64() - started < ready_timeout_ms);
    if (status != WAIT_OBJECT_0) {
        if (status != WAIT_OBJECT_0 + 1) {
            TerminateProcess(process.value, 1);
            WaitForSingleObject(process.value, 5000);
            if (closing) throw std::runtime_error("launch_cancelled");
            throw std::runtime_error(status == WAIT_TIMEOUT ? "launch_timeout" : "create_process");
        }
        DWORD exit_code{};
        if (!GetExitCodeProcess(process.value, &exit_code)) throw std::runtime_error("create_process");
        if (exit_code == 3) throw std::runtime_error("adapter_incompatible");
        if (exit_code == 4) throw std::runtime_error("server_connection");
        throw std::runtime_error("game_exited");
    }
    report(stage::in_game);
    if (WaitForSingleObject(process.value, INFINITE) != WAIT_OBJECT_0) throw std::runtime_error("create_process");
    DWORD exit_code{};
    if (!GetExitCodeProcess(process.value, &exit_code) || exit_code != 0)
        throw std::runtime_error("game_exited");
}

using sink = std::function<void(const char*, std::size_t)>;

void stage_and_run(const std::filesystem::path& executable, const std::string& address,
                   unsigned port, const std::string& nickname, const std::function<void(stage)>& report,
                   const std::function<void(const sink&)>& read, const std::atomic_bool& closing)
{
    if (closing) throw std::runtime_error("launch_cancelled");
    if (!executable.is_absolute() || !std::filesystem::is_regular_file(executable))
        throw std::runtime_error("no_game");
    if (!valid_address(address) || port == 0 || port > 65535) throw std::runtime_error("bad_endpoint");

    report(stage::downloading);
    const staging files;
    const auto temporary = files.directory / L"adapter.part";
    const auto adapter = files.directory / L"adapter.dll";
    std::ofstream output(temporary, std::ios::binary);
    if (!output) throw std::runtime_error("download_failed");
    std::uint64_t received = 0;
    read([&](const char* bytes, std::size_t size) {
        if (closing) throw std::runtime_error("launch_cancelled");
        if (size > max_adapter_bytes - received || !output.write(bytes, static_cast<std::streamsize>(size)))
            throw std::runtime_error("download_failed");
        received += size;
    });
    output.close();
    if (closing) throw std::runtime_error("launch_cancelled");
    if (!output || !received) throw std::runtime_error("download_failed");
    std::filesystem::rename(temporary, adapter);
    start_process(executable, adapter, address, port, nickname, report, closing);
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

}

bool valid_address(const std::string& address)
{
    return mp::is_ipv4_address(address);
}

std::vector<game> catalog()
{
    const download::source source(catalog_url, 5000);
    std::string body;
    source.get(source.manifest_path, "catalog_unavailable", [&](const char* bytes, DWORD size) {
        if (size > max_catalog_bytes - body.size()) throw std::runtime_error("catalog_invalid");
        body.append(bytes, size);
    });
    return parse_catalog(body);
}

void run(const std::filesystem::path& executable, const game& selected, const std::string& address,
         unsigned port, const std::string& nickname, const std::function<void(stage)>& report,
         const std::atomic_bool& closing)
{
    if (!valid_adapter(selected.adapter)) throw std::runtime_error("catalog_invalid");
    stage_and_run(executable, address, port, nickname, report, [&](const sink& consume) {
        const download::source source(catalog_url);
        source.get(source.base_path + text::to_wide(selected.adapter), "adapter_missing", consume);
    }, closing);
}

int run_test(const std::filesystem::path& path, const std::filesystem::path& executable,
             const std::string& address, unsigned port, bool cancel_staging)
{
    int result = 0;
    try {
        std::string body;
        local_read(path, "catalog_unavailable", [&](const char* bytes, std::size_t size) {
            if (size > max_catalog_bytes - body.size()) throw std::runtime_error("catalog_invalid");
            body.append(bytes, size);
        });
        const auto games = parse_catalog(body);
        if (games.size() != 1) throw std::runtime_error("catalog_invalid");
        std::atomic_bool closing{false};
        stage_and_run(executable, address, port, "LauncherTest", [](stage) {}, [&](const sink& consume) {
            local_read(path.parent_path() / text::to_wide(games.front().adapter), "adapter_missing",
                [&](const char* bytes, std::size_t size) {
                    consume(bytes, size);
                    if (cancel_staging) closing = true;
                });
        }, closing);
    } catch (const std::exception& error) {
        const std::string_view message(error.what());
        if (message == "catalog_invalid" || message == "catalog_unavailable") result = 10;
        else if (message == "adapter_missing") result = 11;
        else if (message == "adapter_incompatible") result = 12;
        else if (message == "game_exited") result = 13;
        else if (message == "launch_timeout") result = 14;
        else if (message == "launch_cancelled") result = 16;
        else result = 15;
        launcher_log::write("ERROR", error.what());
    }
    return result;
}

}
