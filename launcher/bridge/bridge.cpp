#include "bridge/bridge.hpp"
#include "platform/launcher_update.hpp"
#include "app/log.hpp"
#include "app/webview_host.hpp"
#include "app/window.hpp"
#include "game/game_launch.hpp"
#include "platform/game_install.hpp"
#include "platform/wide_text.hpp"

#include <ShObjIdl.h>
#include <shellapi.h>
#include <winhttp.h>
#include <algorithm>
#include <chrono>
#include <thread>
#include <nlohmann/json.hpp>
#include <launch/samp_launch_params.hpp>

namespace {
	constexpr wchar_t launcher_user_agent[] = L"OrvexRP Launcher/1.0";
	constexpr INTERNET_PORT arizona_http_port = 825;

	struct http_handle {
		HINTERNET value;
		~http_handle() { if (value) WinHttpCloseHandle(value); }
	};

	std::string fetch_https(const wchar_t* host, const wchar_t* path)
	{
		const http_handle session{ WinHttpOpen(launcher_user_agent, WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY,
			WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0) };
		if (!session.value)
			return {};
		WinHttpSetTimeouts(session.value, 5000, 5000, 5000, 5000);
		const http_handle connection{ WinHttpConnect(session.value, host, INTERNET_DEFAULT_HTTPS_PORT, 0) };
		if (!connection.value)
			return {};
		const http_handle request{ WinHttpOpenRequest(connection.value, L"GET", path, nullptr,
			WINHTTP_NO_REFERER, WINHTTP_DEFAULT_ACCEPT_TYPES, WINHTTP_FLAG_SECURE | WINHTTP_FLAG_REFRESH) };
		if (!request.value || !WinHttpSendRequest(request.value, WINHTTP_NO_ADDITIONAL_HEADERS, 0,
			WINHTTP_NO_REQUEST_DATA, 0, 0, 0) || !WinHttpReceiveResponse(request.value, nullptr))
			return {};

		DWORD status = 0;
		DWORD size = sizeof(status);
		if (!WinHttpQueryHeaders(request.value, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER,
			WINHTTP_HEADER_NAME_BY_INDEX, &status, &size, WINHTTP_NO_HEADER_INDEX) || status != 200)
			return {};

		std::string html;
		char buffer[8192];
		DWORD received = 0;
		while (WinHttpReadData(request.value, buffer, sizeof(buffer), &received)) {
			if (!received)
				return html;
			html.append(buffer, received);
			if (html.size() > 2 * 1024 * 1024)
				break;
		}
		return {};
	}

	void probe_server_http(const arizona::server_t& server)
	{
		const http_handle session{ WinHttpOpen(launcher_user_agent, WINHTTP_ACCESS_TYPE_NO_PROXY,
			WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0) };
		constexpr int timeout_ms = 1000;
		if (!session.value || !WinHttpSetTimeouts(session.value, timeout_ms, timeout_ms, timeout_ms, timeout_ms))
			return launcher_log::error("server HTTP probe setup");

		const auto host = text::to_wide(server.host);
		for (const INTERNET_PORT port : { static_cast<INTERNET_PORT>(INTERNET_DEFAULT_HTTP_PORT), arizona_http_port }) {
			const auto url = "http://" + server.host + ":" + std::to_string(port) + "/";
			const auto start = std::chrono::steady_clock::now();
			const http_handle connection{ WinHttpConnect(session.value, host.c_str(), port, 0) };
			const http_handle request{ connection.value ? WinHttpOpenRequest(connection.value, L"GET", L"/", nullptr,
				WINHTTP_NO_REFERER, WINHTTP_DEFAULT_ACCEPT_TYPES, 0) : nullptr };
			DWORD redirects = WINHTTP_OPTION_REDIRECT_POLICY_NEVER;
			DWORD status = 0;
			DWORD size = sizeof(status);
			if (!request.value || !WinHttpSetOption(request.value, WINHTTP_OPTION_REDIRECT_POLICY, &redirects, sizeof(redirects)) ||
				!WinHttpSendRequest(request.value, WINHTTP_NO_ADDITIONAL_HEADERS, 0, WINHTTP_NO_REQUEST_DATA, 0, 0, 0) ||
				!WinHttpReceiveResponse(request.value, nullptr) ||
				!WinHttpQueryHeaders(request.value, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER,
					WINHTTP_HEADER_NAME_BY_INDEX, &status, &size, WINHTTP_NO_HEADER_INDEX)) {
				const auto error = GetLastError();
				launcher_log::error(url.c_str(), error);
				continue;
			}
			const auto elapsed = std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - start);
			launcher_log::write("INFO", url + " HTTP " + std::to_string(status) + " in " + std::to_string(elapsed.count()) + " ms");
		}
	}

}
c_bridge::c_bridge(c_window& window, c_webview_host& webview, settings::values_t values, bool after_update, bool dev_mode)
	: m_window(window), m_webview(webview), m_settings(std::move(values)), m_dev_mode(dev_mode),
	  m_update_checked(after_update)
{
}

void c_bridge::on_message(const std::string& json)
{
	const auto message = nlohmann::json::parse(json, nullptr, false);
	if (!message.is_object() || !message.contains("type") || !message["type"].is_string())
		return;
	const auto type = message["type"].get<std::string>();
	const auto id_field = message.find("serverId");
	const auto server_id = id_field != message.end() && id_field->is_string() ? id_field->get<std::string>() : std::string{};
	if (type == "ready") {
		m_webview.show();
		send_settings();
		check_launcher_update();
		load_news();
		load_servers();
	} else if (type == "servers.refresh") {
		load_servers();
	} else if (type == "servers.ping") {
		if (find_server(server_id)) {
			m_ping_target = server_id;
			ping_server();
		}
	} else if (type == "nickname.set") {
		if (!message.contains("nickname") || !message["nickname"].is_string())
			return;
		const auto nickname = message["nickname"].get<std::string>();
		if (!settings::is_valid_nickname(nickname))
			return send_error("bad_nickname");
		auto updated = m_settings;
		updated.m_nickname = nickname;
		if (!settings::save(updated))
			return send_error("settings_save");
		m_settings = std::move(updated);
		send_settings();
	} else if (type == "pickInstallFolder") {
		if (!m_install_running)
			pick_install_folder();
	} else if (type == "play") {
		play(server_id);
	} else if (type == "verifyFiles") {
		prepare_game(std::nullopt);
	} else if (type == "window.drag") {
		m_window.drag();
	} else if (type == "window.minimize") {
		m_window.minimize();
	} else if (type == "window.close") {
		m_window.close();
	} else if (type == "news.open") {
		std::wstring url = L"https://t.me/orvexmp";
		if (const auto id = message.find("id"); id != message.end() && id->is_number_unsigned())
			url += L"/" + std::to_wstring(id->get<unsigned long long>());
		ShellExecuteW(m_window.handle(), L"open", url.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
	}
}

void c_bridge::send_settings()
{
	m_webview.post(nlohmann::json{
		{ "type", "settings" }, { "nickname", m_settings.m_nickname },
		{ "language", m_settings.m_language },
		{ "installPath", text::to_utf8(m_settings.m_install_path.wstring()) },
	}.dump());
}

void c_bridge::check_launcher_update()
{
	constexpr auto package = "launcher";
	if (m_dev_mode)
		launcher_log::write("INFO", "Launcher update skipped in -dev mode.");
	if (m_dev_mode || m_update_checked || m_settings.m_launcher_manifest_url.empty()) {
		if (!m_update_running && !m_install_running)
			send_install_progress(package, "idle");
		return;
	}
	m_update_checked = true;
	m_update_running = true;
	send_install_progress(package, "manifest");
	std::thread([this, package, url = m_settings.m_launcher_manifest_url] {
		std::string hash;
		bool failed = false;
		try {
			hash = launcher_update::stage(url, [&](std::uint64_t done, std::uint64_t total) {
				m_window.post([this, package, done, total] { send_install_progress(package, "restoring", done, total); });
			});
		} catch (const launcher_update::check_unavailable& failure) {
			launcher_log::write("WARN", std::string("Launcher update check unavailable: ") + failure.what());
		} catch (const std::exception& failure) {
			launcher_log::write("WARN", std::string("Launcher update: ") + failure.what());
			failed = true;
		}
		m_window.post([this, package, hash, failed] {
			try {
				if (!hash.empty() && launcher_update::start_helper(hash)) {
					m_window.close();
					return;
				}
			} catch (const std::exception& failure) {
				launcher_log::write("WARN", std::string("Launcher updater: ") + failure.what());
			}
			m_update_running = false;
			send_install_progress(package, "idle");
			if (failed || !hash.empty())
				send_error("launcher_update_failed", package);
		});
	}).detach();
}

void c_bridge::send_error(const char* code, const char* package, const std::string& detail)
{
	nlohmann::json error{ { "type", "error" }, { "code", code } };
	if (package)
		error["package"] = package;
	if (!detail.empty())
		error["detail"] = detail;
	m_webview.post(error.dump());
}

void c_bridge::load_news()
{
	if (m_news_requested)
		return;
	m_news_requested = true;
	std::thread([this] {
		auto message = nlohmann::json{ { "type", "news" }, { "html", fetch_https(L"t.me", L"/s/orvexmp") } }
			.dump(-1, ' ', false, nlohmann::json::error_handler_t::replace);
		m_window.post([this, message = std::move(message)] { m_webview.post(message); });
	}).detach();
}

void c_bridge::load_servers()
{
	if (m_servers_loading)
		return;
	m_servers_loading = true;
	std::thread([this] {
		auto servers = arizona::parse_catalog(fetch_https(L"api.arizona-five.com", L"/launcher/servers"));
		m_window.post([this, servers = std::move(servers)]() mutable {
			m_servers_loading = false;
			if (servers.empty()) {
				m_webview.post(R"({"type":"servers","items":null})");
				return;
			}
			m_servers = std::move(servers);
			auto items = nlohmann::json::array();
			for (const auto& server : m_servers) {
				items.push_back({
					{ "id", server.id }, { "name", server.name }, { "online", server.online },
					{ "capacity", server.capacity }, { "password", server.password },
				});
			}
			m_webview.post(nlohmann::json{ { "type", "servers" }, { "items", std::move(items) } }.dump());
		});
	}).detach();
}

const arizona::server_t* c_bridge::find_server(const std::string& id) const
{
	const auto server = std::find_if(m_servers.begin(), m_servers.end(),
		[&](const auto& item) { return item.id == id; });
	return server == m_servers.end() ? nullptr : &*server;
}

void c_bridge::ping_server()
{
	if (m_ping_running)
		return;
	const auto server = find_server(m_ping_target);
	if (!server)
		return;
	m_ping_running = true;
	std::thread([this, server = *server] {
		const auto latency = arizona::ping(server);
		m_window.post([this, id = server.id, latency] {
			m_ping_running = false;
			m_webview.post(nlohmann::json{
				{ "type", "server.ping" }, { "serverId", id },
				{ "latency", latency ? nlohmann::json(*latency) : nlohmann::json(nullptr) },
			}.dump());
			if (id != m_ping_target)
				ping_server();
		});
	}).detach();
}

void c_bridge::pick_install_folder()
{
	const auto error_code = "pick_install_folder";
	Microsoft::WRL::ComPtr<IFileOpenDialog> dialog;
	if (FAILED(CoCreateInstance(CLSID_FileOpenDialog, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&dialog))))
		return send_error(error_code);
	if (FAILED(dialog->SetOptions(FOS_FORCEFILESYSTEM | FOS_PATHMUSTEXIST | FOS_PICKFOLDERS)))
		return send_error(error_code);
	if (!m_settings.m_install_path.empty()) {
		Microsoft::WRL::ComPtr<IShellItem> current;
		if (SUCCEEDED(SHCreateItemFromParsingName(m_settings.m_install_path.c_str(), nullptr, IID_PPV_ARGS(&current))))
			dialog->SetFolder(current.Get());
	}
	const auto result = dialog->Show(m_window.handle());
	if (result == HRESULT_FROM_WIN32(ERROR_CANCELLED))
		return;
	Microsoft::WRL::ComPtr<IShellItem> item;
	PWSTR path = nullptr;
	if (FAILED(result) || FAILED(dialog->GetResult(&item)) || FAILED(item->GetDisplayName(SIGDN_FILESYSPATH, &path)))
		return send_error(error_code);
	auto updated = m_settings;
	updated.m_install_path = path;
	CoTaskMemFree(path);
	if (!settings::save(updated))
		return send_error("settings_save");
	m_settings = std::move(updated);
	send_settings();
}

void c_bridge::play(const std::string& id)
{
	if (m_install_running || m_launch_running || m_update_running)
		return;
	if (m_settings.m_nickname.empty())
		return send_error("bad_nickname");
	const auto server = find_server(id);
	if (!server)
		return send_error("no_server");
	if (server->password)
		return send_error("server_locked");
	prepare_game(*server);
}

void c_bridge::prepare_game(std::optional<arizona::server_t> server)
{
	if (m_install_running || m_launch_running || m_update_running)
		return;
	if (m_settings.m_install_path.empty())
		return send_error("pick_install_folder");
	if (server && m_dev_mode)
		return launch_game(*server, m_settings.m_install_path);
	m_install_running = true;
	send_install_progress(game_install::game_package, "manifest");
	std::thread([this, server = std::move(server), root = m_settings.m_install_path,
		game_url = m_settings.m_game_manifest_url, multiplayer_url = m_settings.m_multiplayer_manifest_url] {
		std::string error, detail;
		const char* current_package = game_install::game_package;
		std::string_view last_stage = "manifest";
		std::uint64_t last_done = 0;
		auto last_update = std::chrono::steady_clock::now();
		try {
			game_install::repair(root, game_url, multiplayer_url, settings::data_directory(), !server,
				[&](const char* package, const char* stage, std::uint64_t done, std::uint64_t total) {
				const auto now = std::chrono::steady_clock::now();
				if (current_package == package && last_stage == stage && (last_done > 0 || done == 0) && done != total &&
					now - last_update < std::chrono::milliseconds(100))
					return;
				current_package = package;
				last_stage = stage;
				last_done = done;
				last_update = now;
				m_window.post([this, package, stage, done, total] { send_install_progress(package, stage, done, total); });
			});
		} catch (const game_install::path_conflict& failure) {
			error = "install_path_conflict";
			detail = failure.what();
			current_package = nullptr;
		} catch (const game_install::manifest_error& failure) {
			launcher_log::write("ERROR", std::string("Manifest (") + current_package + "): " + failure.what());
			error = "install_manifest";
		} catch (const std::filesystem::filesystem_error& failure) {
			launcher_log::write("ERROR", failure.what());
			error = "install_disk";
		} catch (const std::runtime_error& failure) {
			error = failure.what();
			launcher_log::write("ERROR", std::string("Install (") + current_package + ", " +
				std::string(last_stage) + "): " + error);
		} catch (const std::exception& failure) {
			launcher_log::write("ERROR", failure.what());
			error = "install_manifest";
		}
		if (server && error.empty())
			probe_server_http(*server);
		m_window.post([this, server, root, error, detail, current_package] {
			m_install_running = false;
			if (!error.empty()) {
				send_install_progress(game_install::game_package, "idle");
				return send_error(error.c_str(), current_package, detail);
			}
			send_install_progress(game_install::game_package, server ? "idle" : "verified");
			if (server)
				launch_game(*server, root);
		});
	}).detach();
}

void c_bridge::send_install_progress(const char* package, const char* stage, std::uint64_t done, std::uint64_t total)
{
	m_webview.post(nlohmann::json{
		{ "type", "install.progress" }, { "package", package }, { "stage", stage }, { "done", done }, { "total", total },
	}.dump());
}

void c_bridge::launch_game(const arizona::server_t& server, const std::filesystem::path& install_root)
{
	if (m_launch_running)
		return;
	const auto game = install_root / game_install::executable;
	if (!game_launch::is_pe_image(game, IMAGE_FILE_MACHINE_AMD64))
		return send_error("no_game");
	const auto client = game_launch::find_client_dll(install_root);
	if (client.empty())
		return send_error("client_missing");

	samp_launch::values_t values;
	values.m_host = server.host;
	values.m_port = server.port;
	values.m_profile = samp_launch::e_profile::r5;
	values.m_nickname = m_settings.m_nickname;
	if (!samp_launch::is_valid(values))
		return send_error("bad_nickname");

	m_launch_running = true;
	const auto server_id = server.id;
	std::thread([this, server_id, game, client, values] {
		// The launcher owns the game session: an already running SanAndreas.exe is closed before the new one starts.
		const auto running = game_launch::find_running_games();
		if (!running.empty() && !game_launch::terminate_games(running)) {
			m_window.post([this] {
				m_launch_running = false;
				send_launch_stage("idle");
				send_error("kill_failed");
			});
			return;
		}
		launcher_log::write("INFO", "Launching Arizona; game=" + text::to_utf8(game.wstring()) + "; client=" +
			text::to_utf8(client.wstring()) + "; endpoint=" + values.m_host + ":" + std::to_string(values.m_port));
		const auto on_stage = [this, server_id](game_launch::e_stage stage) {
			const char* name = stage == game_launch::e_stage::starting ? "starting"
				: stage == game_launch::e_stage::injecting ? "injecting" : "in_game";
			m_window.post([this, server_id, name, stage] {
				send_launch_stage(name, server_id);
				if (stage == game_launch::e_stage::in_game)
					m_window.minimize();
			});
		};
		const auto error = game_launch::run(game, client, values, on_stage);
		m_window.post([this, error] {
			m_launch_running = false;
			send_launch_stage("idle");
			m_window.restore();
			if (!error.empty())
				send_error(error.c_str());
		});
	}).detach();
}

void c_bridge::send_launch_stage(const char* stage, const std::string& server_id)
{
	nlohmann::json message{ { "type", "launch.stage" }, { "stage", stage } };
	if (!server_id.empty())
		message["serverId"] = server_id;
	m_webview.post(message.dump());
}
