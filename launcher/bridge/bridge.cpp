#include "bridge/bridge.hpp"

#include "app/log.hpp"
#include "app/webview_host.hpp"
#include "app/window.hpp"
#include "platform/download.hpp"
#include "platform/wide_text.hpp"

#include <shellapi.h>
#include <shobjidl.h>
#include <wrl/client.h>

#include <algorithm>
#include <thread>
#include <nlohmann/json.hpp>

namespace {

using nlohmann::json;

std::string string_field(const json& message, const char* key)
{
    const auto found = message.find(key);
    return found != message.end() && found->is_string() ? found->get<std::string>() : std::string{};
}

}

c_bridge::c_bridge(c_window& window, c_webview_host& webview, settings::values_t values,
                   std::filesystem::path fixture_catalog)
    : m_window(window), m_webview(webview), m_settings(std::move(values)), m_fixture_catalog(std::move(fixture_catalog))
{
}

void c_bridge::shutdown()
{
    m_stop.signal();
    if (m_catalog_worker.joinable()) m_catalog_worker.join();
    if (m_news_worker.joinable()) m_news_worker.join();
    for (auto& slot : m_launches)
        if (slot.worker.joinable()) slot.worker.join();
}

void c_bridge::on_message(const std::string& body)
{
    if (m_stop.signaled()) return;
    const auto message = json::parse(body, nullptr, false);
    if (!message.is_object()) return;
    const auto type = string_field(message, "type");
    if (type == "ready") {
        m_webview.show();
        send_settings();
        send_launch();
        load_games();
        load_news();
    } else if (type == "nickname.set") {
        save_nickname(string_field(message, "nickname"));
    } else if (type == "secondGame.set") {
        if (const auto allow = message.find("allow"); allow != message.end() && allow->is_boolean())
            save_allow_second_game(allow->get<bool>());
    } else if (type == "news.open") {
        std::wstring url = L"https://t.me/orvexmp";
        if (const auto id = message.find("id"); id != message.end() && id->is_number_unsigned())
            url += L"/" + std::to_wstring(id->get<unsigned long long>());
        ShellExecuteW(m_window.handle(), L"open", url.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
    } else if (type == "games.refresh") {
        load_games();
    } else if (type == "window.drag") {
        m_window.drag();
    } else if (type == "window.minimize") {
        m_window.minimize();
    } else if (type == "window.close") {
        m_window.close();
    } else if (type == "game.pick" || type == "play") {
        if (!can_play()) return;
        const auto name = string_field(message, "game");
        const auto game = std::find_if(m_games.begin(), m_games.end(), [&](const auto& item) {
            return item.name == name;
        });
        if (game == m_games.end()) return send_error("select_game");
        if (type == "game.pick") return pick_executable(name);
        const auto address = string_field(message, "address");
        const auto port_field = message.find("port");
        const auto port = port_field != message.end() && port_field->is_number_unsigned()
            ? port_field->get<std::uint64_t>() : 0;
        if (!game_launch::valid_address(address) || port == 0 || port > 65535) return send_error("bad_endpoint");
        const auto nickname = string_field(message, "nickname");
        if (!settings::is_valid_nickname(nickname)) return send_error("bad_nickname");
        play(*game, address, static_cast<unsigned>(port), nickname);
    }
}

void c_bridge::send_settings()
{
    auto executables = json::object();
    for (const auto& [name, executable] : m_settings.m_executables)
        executables[name] = text::to_utf8(executable.native());
    m_webview.post(json{{"type", "settings"}, {"executables", std::move(executables)},
        {"nickname", m_settings.m_nickname}, {"language", m_settings.m_language}, {"address", m_settings.m_address},
        {"port", m_settings.m_port}, {"allowSecondGame", m_settings.m_allow_second_game}}.dump());
}

std::size_t c_bridge::running_games() const
{
    return std::count_if(m_launches.begin(), m_launches.end(), [](const auto& slot) {
        return slot.stage == game_launch::stage::in_game;
    });
}

bool c_bridge::launch_pending() const
{
    return std::any_of(m_launches.begin(), m_launches.end(), [](const auto& slot) {
        return slot.stage && slot.stage != game_launch::stage::in_game;
    });
}

bool c_bridge::can_play() const
{
    return !m_catalog_loading && !launch_pending() &&
        running_games() < (m_settings.m_allow_second_game ? m_launches.size() : 1);
}

void c_bridge::send_launch()
{
    const auto running = running_games();
    const char* stage = running ? "in_game" : "idle";
    for (const auto& slot : m_launches) {
        if (slot.stage == game_launch::stage::downloading) stage = "downloading";
        if (slot.stage == game_launch::stage::starting) stage = "starting";
    }
    m_webview.post(json{{"type", "launch"}, {"stage", stage}, {"runningGames", running},
        {"canPlay", can_play()}, {"canRefresh", can_play()}}.dump());
}

void c_bridge::send_error(const char* code)
{
    m_webview.post(json{{"type", "error"}, {"code", code}}.dump());
}

void c_bridge::save_nickname(const std::string& nickname)
{
    if (!settings::is_valid_nickname(nickname)) return send_error("bad_nickname");
    if (nickname == m_settings.m_nickname) return;
    auto updated = m_settings;
    updated.m_nickname = nickname;
    if (!settings::save(updated)) return send_error("settings_save");
    m_settings = std::move(updated);
    send_settings();
}

void c_bridge::save_allow_second_game(bool allow)
{
    if (allow == m_settings.m_allow_second_game) return;
    auto updated = m_settings;
    updated.m_allow_second_game = allow;
    if (!settings::save(updated)) return send_error("settings_save");
    m_settings = std::move(updated);
    send_settings();
    send_launch();
}

void c_bridge::load_news()
{
    if (m_news_requested) return;
    m_news_requested = true;
    m_news_worker = std::thread([this] {
        std::string html;
        try {
            constexpr std::size_t limit = 2 * 1024 * 1024;
            const download::source source("https://t.me/s/orvexmp", 5000);
            source.get(source.manifest_path, "news_unavailable", m_stop, [&](const char* bytes, DWORD size) {
                if (size > limit - html.size()) throw std::runtime_error("news_unavailable");
                html.append(bytes, size);
            });
        } catch (const std::exception&) {
            html.clear();
        }
        if (m_stop.signaled()) return;
        auto message = json{{"type", "news"}, {"html", std::move(html)}}
            .dump(-1, ' ', false, json::error_handler_t::replace);
        m_window.post([this, message = std::move(message)] { m_webview.post(message); });
    });
}

void c_bridge::load_games()
{
    if (!can_play()) return;
    if (m_catalog_worker.joinable()) m_catalog_worker.join();
    m_catalog_loading = true;
    send_launch();
    m_webview.post(R"({"type":"games.loading"})");
    m_catalog_worker = std::thread([this] {
        std::vector<game_launch::game> games;
        std::string error;
        try {
            games = m_fixture_catalog.empty() ? game_launch::catalog(m_stop) :
                game_launch::catalog_local(m_fixture_catalog, m_stop);
        } catch (const std::exception& failure) {
            if (m_stop.signaled()) return;
            launcher_log::write("WARN", failure.what());
            error = std::string_view(failure.what()) == "catalog_invalid" ? "catalog_invalid" : "catalog_unavailable";
        }
        if (m_stop.signaled()) return;
        m_window.post([this, games = std::move(games), error = std::move(error)]() mutable {
            m_catalog_loading = false;
            m_games = std::move(games);
            auto names = json::array();
            for (const auto& game : m_games) names.push_back(game.name);
            m_webview.post(json{{"type", "games"}, {"items", std::move(names)}}.dump());
            send_launch();
            if (!error.empty()) send_error(error.c_str());
        });
    });
}

void c_bridge::pick_executable(const std::string& name)
{
    Microsoft::WRL::ComPtr<IFileOpenDialog> dialog;
    if (FAILED(CoCreateInstance(CLSID_FileOpenDialog, nullptr, CLSCTX_INPROC_SERVER,
                                IID_PPV_ARGS(dialog.GetAddressOf())))) return send_error("no_game");
    dialog->SetOptions(FOS_FORCEFILESYSTEM | FOS_FILEMUSTEXIST | FOS_PATHMUSTEXIST);
    const COMDLG_FILTERSPEC filter[] = {{L"Executable files", L"*.exe"}};
    dialog->SetFileTypes(1, filter);
    const auto shown = dialog->Show(m_window.handle());
    if (shown == HRESULT_FROM_WIN32(ERROR_CANCELLED)) return;
    Microsoft::WRL::ComPtr<IShellItem> item;
    PWSTR path = nullptr;
    if (FAILED(shown) || FAILED(dialog->GetResult(item.GetAddressOf())) ||
        FAILED(item->GetDisplayName(SIGDN_FILESYSPATH, &path))) return send_error("no_game");
    auto updated = m_settings;
    updated.m_executables[name] = path;
    CoTaskMemFree(path);
    if (!settings::save(updated)) return send_error("settings_save");
    m_settings = std::move(updated);
    send_settings();
}

void c_bridge::play(const game_launch::game& selected, const std::string& address, unsigned port,
                    const std::string& nickname)
{
    const auto found = m_settings.m_executables.find(selected.name);
    if (found == m_settings.m_executables.end()) return send_error("no_game");
    const auto executable = found->second;
    auto updated = m_settings;
    updated.m_address = address;
    updated.m_port = port;
    updated.m_nickname = nickname;
    if (!settings::save(updated)) return send_error("settings_save");
    m_settings = std::move(updated);
    const auto free = std::find_if(m_launches.begin(), m_launches.end(), [](const auto& slot) { return !slot.stage; });
    const auto index = static_cast<std::size_t>(free - m_launches.begin());
    if (free->worker.joinable()) free->worker.join();
    free->stage = game_launch::stage::downloading;
    send_launch();
    free->worker = std::thread([this, selected, executable, address, port, nickname, index] {
        std::string error;
        try {
            const auto report = [this, index](game_launch::stage stage) {
                if (m_stop.signaled() || stage == game_launch::stage::downloading) return;
                m_window.post([this, stage, index] {
                    m_launches[index].stage = stage;
                    send_launch();
                    if (stage == game_launch::stage::in_game && !m_settings.m_allow_second_game)
                        m_window.minimize();
                });
            };
            if (m_fixture_catalog.empty()) game_launch::run(executable, selected, address, port, nickname, report, m_stop);
            else game_launch::run_local(m_fixture_catalog, executable, selected, address, port, nickname, report, m_stop);
        } catch (const download::network_error& failure) {
            if (m_stop.signaled()) return;
            launcher_log::error("Download adapter", failure.code);
            error = "download_failed";
        } catch (const std::exception& failure) {
            if (m_stop.signaled()) return;
            launcher_log::write("ERROR", failure.what());
            error = failure.what();
        }
        if (m_stop.signaled()) return;
        m_window.post([this, index, error = std::move(error)] {
            m_launches[index].stage.reset();
            if (running_games() == 0 && !launch_pending()) m_window.restore();
            send_launch();
            if (!error.empty()) send_error(error.c_str());
        });
    });
}
