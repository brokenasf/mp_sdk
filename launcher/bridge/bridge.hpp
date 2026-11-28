#pragma once

#include "game/game_launch.hpp"
#include "platform/settings.hpp"

#include <array>
#include <optional>
#include <thread>

class c_window;
class c_webview_host;

class c_bridge {
public:
    c_bridge(c_window& window, c_webview_host& webview, settings::values_t values,
             std::filesystem::path fixture_catalog = {});
    void on_message(const std::string& json);
    void shutdown();

private:
    void send_settings();
    void load_games();
    void load_news();
    void save_nickname(const std::string& nickname);
    void save_allow_second_game(bool allow);
    void pick_executable(const std::string& name);
    void play(const game_launch::game& selected, const std::string& address, unsigned port, const std::string& nickname);
    void send_error(const char* code);
    std::size_t running_games() const;
    bool launch_pending() const;
    bool can_play() const;
    void send_launch();

    struct launch_slot {
        std::optional<game_launch::stage> stage;
        std::thread worker;
    };

    c_window& m_window;
    c_webview_host& m_webview;
    settings::values_t m_settings;
    const std::filesystem::path m_fixture_catalog;
    std::vector<game_launch::game> m_games;
    bool m_catalog_loading = false;
    bool m_news_requested = false;
    cancellation::event m_stop;
    std::thread m_catalog_worker;
    std::thread m_news_worker;
    std::array<launch_slot, 2> m_launches;
};
