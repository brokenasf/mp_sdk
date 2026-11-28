#pragma once

#include <Windows.h>
#include <shellapi.h>
#include <wrl.h>

#include <WebView2.h>

#include <functional>
#include <string>

class c_window;

/**
 * WebView2 inside the launcher window. Embedded Vite resources are served at https://launcher.local/.
 * Navigation away from that host and new windows are blocked. Window thread only.
 */
class c_webview_host {
public:
	using on_message_t = std::function<void(const std::string& json)>;

	// Starts the asynchronous creation. False (after a message box) when the runtime cannot start.
	bool create(c_window& window, on_message_t on_message);
	void close();
	void show();

	// JSON text to the page (window.chrome.webview "message" event). Dropped before the page has loaded.
	void post(const std::string& json);
	void resize(const RECT& bounds);

private:
	void on_controller(ICoreWebView2Controller* controller);
	HRESULT serve_ui(ICoreWebView2WebResourceRequestedEventArgs* args) const;

	c_window* m_window = nullptr;
	on_message_t m_on_message;
	bool m_closing = false;
	Microsoft::WRL::ComPtr<ICoreWebView2Environment> m_environment;
	Microsoft::WRL::ComPtr<ICoreWebView2Controller> m_controller;
	Microsoft::WRL::ComPtr<ICoreWebView2> m_webview;
};
