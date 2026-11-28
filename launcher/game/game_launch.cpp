#include "game/game_launch.hpp"

#include "app/log.hpp"
#include "game/game_process.hpp"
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

constexpr char catalog_url[] = "https://s3.orvex.download/games/catalog.json";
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
        if (const auto method = entry.find("launch"); method != entry.end()) {
            if (*method == "inject") item.method = launch_method::inject;
            else if (*method != "direct") throw std::runtime_error("catalog_invalid");
        }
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

[[noreturn]] void report_early_exit(HANDLE process)
{
    DWORD exit_code{};
    if (!GetExitCodeProcess(process, &exit_code)) throw std::runtime_error("create_process");
    if (exit_code == 3) throw std::runtime_error("adapter_incompatible");
    if (exit_code == 4) throw std::runtime_error("server_connection");
    throw std::runtime_error("game_exited");
}

void start_process(const std::filesystem::path& executable, const std::filesystem::path& adapter,
                   const std::string& address, unsigned port, const std::string& nickname,
                   const std::function<void(stage)>& report, const cancellation::event& stop,
                   launch_method method)
{
    stop.throw_if_signaled();
    const auto name = mp::adapter_ready_event_prefix + unique_name();
    SetLastError(ERROR_SUCCESS);
    const handle event{CreateEventW(nullptr, TRUE, FALSE, name.c_str())};
    if (!event.value || GetLastError() == ERROR_ALREADY_EXISTS) throw std::runtime_error("create_process");

    const std::wstring arguments = quote(adapter.native()) +
        L" " + quote(text::to_wide(address)) + L" " + std::to_wstring(port) +
        L" " + quote(text::to_wide(nickname)) + L" --ready-event " + quote(name);
    game_process::c_process child;
    if (!child.create(executable, arguments)) throw std::runtime_error("create_process");
    const auto process = child.handle();
    constexpr DWORD ready_timeout_ms = 15000;
    const auto deadline = GetTickCount64() + ready_timeout_ms;
    const auto remaining = [deadline] {
        const auto now = GetTickCount64();
        return now < deadline ? static_cast<DWORD>(deadline - now) : 0;
    };
    report(stage::starting);
    if (method == launch_method::inject) {
        constexpr DWORD protocol_version = 1;
        const auto startup_failure = [&] {
            stop.throw_if_signaled();
            if (WaitForSingleObject(process, 0) == WAIT_OBJECT_0) report_early_exit(process);
            throw std::runtime_error(remaining() ? "adapter_incompatible" : "launch_timeout");
        };
        stop.throw_if_signaled();
        if (!child.load_library(adapter, stop.handle(), deadline)) startup_failure();
        stop.throw_if_signaled();
        if (!remaining()) startup_failure();
        if (!child.start_initialize(adapter, &protocol_version, sizeof(protocol_version)) ||
            !child.wait_initialize(remaining(), 0, stop.handle())) {
            // A ready event that won the race with shutdown still owns the child.
            if (!stop.signaled() || WaitForSingleObject(event.value, 0) != WAIT_OBJECT_0) startup_failure();
        }
    }
    const HANDLE wait_handles[] = {event.value, stop.handle(), process};
    const auto status = WaitForMultipleObjects(3, wait_handles, FALSE, remaining());
    if (status != WAIT_OBJECT_0) {
        if (status == WAIT_OBJECT_0 + 2) report_early_exit(process);
        stop.throw_if_signaled();
        throw std::runtime_error(status == WAIT_TIMEOUT ? "launch_timeout" : "create_process");
    }
    report(stage::in_game);
    if (WaitForSingleObject(process, INFINITE) != WAIT_OBJECT_0) throw std::runtime_error("create_process");
    DWORD exit_code{};
    if (!GetExitCodeProcess(process, &exit_code) || exit_code != 0)
        throw std::runtime_error("game_exited");
}

using sink = std::function<void(const char*, std::size_t)>;

void stage_and_run(const std::filesystem::path& executable, const std::string& address,
                   unsigned port, const std::string& nickname, const std::function<void(stage)>& report,
                   const std::function<void(const sink&)>& read, const cancellation::event& stop,
                   launch_method method)
{
    stop.throw_if_signaled();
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
        stop.throw_if_signaled();
        if (size > max_adapter_bytes - received || !output.write(bytes, static_cast<std::streamsize>(size)))
            throw std::runtime_error("download_failed");
        received += size;
    });
    output.close();
    stop.throw_if_signaled();
    if (!output || !received) throw std::runtime_error("download_failed");
    std::filesystem::rename(temporary, adapter);
    start_process(executable, adapter, address, port, nickname, report, stop, method);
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
    if (!valid_adapter(selected.adapter)) throw std::runtime_error("catalog_invalid");
    stage_and_run(executable, address, port, nickname, report, [&](const sink& consume) {
        local_read(path.parent_path() / text::to_wide(selected.adapter), "adapter_missing",
            [&](const char* bytes, std::size_t size) {
                consume(bytes, size);
                if (cancel_staging) stop.signal();
            });
    }, stop, selected.method);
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
    if (!valid_adapter(selected.adapter)) throw std::runtime_error("catalog_invalid");
    stage_and_run(executable, address, port, nickname, report, [&](const sink& consume) {
        const download::source source(catalog_url);
        source.get(source.base_path + text::to_wide(selected.adapter), "adapter_missing", stop, consume);
    }, stop, selected.method);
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
             const std::string& address, unsigned port, test_cancellation cancel)
{
    int result = 0;
    try {
        const cancellation::event stop;
        const auto games = catalog_local(path, stop);
        if (games.size() != 1) throw std::runtime_error("catalog_invalid");
        stage_local(path, executable, games.front(), address, port, "LauncherTest", [&](stage current) {
            if ((cancel == test_cancellation::startup && current == stage::starting) ||
                (cancel == test_cancellation::ready && current == stage::in_game)) stop.signal();
        }, stop, cancel == test_cancellation::staging);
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
