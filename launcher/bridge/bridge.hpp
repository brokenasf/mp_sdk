#pragma once

#include "game/game_launch.hpp"
#include "platform/settings.hpp"

#include <thread>

class c_window;
class c_webview_host;

class c_bridge {
public:
    c_bridge(c_window& window, c_webview_host& webview, settings::values_t values);
    void on_message(const std::string& json);
    void finish_launch_on_close();

private:
    void send_settings();
    void load_games();
    void load_news();
    void save_nickname(const std::string& nickname);
    void pick_executable(const std::string& name);
    void play(const game_launch::game& selected, const std::string& address, unsigned port, const std::string& nickname);
    void send_error(const char* code);

    c_window& m_window;
    c_webview_host& m_webview;
    settings::values_t m_settings;
    std::vector<game_launch::game> m_games;
    bool m_catalog_loading = false;
    bool m_news_requested = false;
    bool m_launch_running = false;
    std::atomic_bool m_closing{false};
    std::thread m_launch_worker;
};
