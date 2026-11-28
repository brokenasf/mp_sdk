#pragma once
#include "platform/settings.hpp"
#include "platform/arizona_servers.hpp"
#include <optional>

class c_window;
class c_webview_host;

class c_bridge {
public:
	c_bridge(c_window& window, c_webview_host& webview, settings::values_t values, bool after_update, bool dev_mode);
	void on_message(const std::string& json);

private:
	void send_settings();
	void send_error(const char* code, const char* package = nullptr, const std::string& detail = {});
	void load_news();
	void check_launcher_update();
	void load_servers();
	void ping_server();
	const arizona::server_t* find_server(const std::string& id) const;
	void pick_install_folder();
	void play(const std::string& id);
	void prepare_game(std::optional<arizona::server_t> server);
	void launch_game(const arizona::server_t& server, const std::filesystem::path& install_root);
	void send_install_progress(const char* package, const char* stage, std::uint64_t done = 0, std::uint64_t total = 0);
	void send_launch_stage(const char* stage, const std::string& server_id = {});

	c_window& m_window;
	c_webview_host& m_webview;
	settings::values_t m_settings;
	const bool m_dev_mode;
	bool m_news_requested = false;
	bool m_servers_loading = false;
	std::vector<arizona::server_t> m_servers;
	std::string m_ping_target;
	bool m_ping_running = false;
	bool m_install_running = false;
	bool m_launch_running = false;
	bool m_update_checked;
	bool m_update_running = false;
};
