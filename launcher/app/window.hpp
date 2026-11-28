#pragma once

#include <Windows.h>

#include <deque>
#include <functional>
#include <mutex>
#include <string>

/**
 * The launcher window: no system frame (the page draws the title bar with «minimize» and «close», as in the reference), fixed
 * size (scaled by the monitor DPI), not resizable. post() runs a function on the window thread from any thread (worker
 * results reach WebView2 this way).
 */
class c_window {
public:
	static constexpr wchar_t k_class_name[] = L"universal_mp.Launcher";
	static constexpr wchar_t k_title[] = L"universal_mp";	// the public name (web/frontend/), also the message box title

	bool create(HINSTANCE instance);
	void show();
	HWND handle() const { return m_handle; }

	void post(std::function<void()> task);
	void set_on_resize(std::function<void(const RECT&)> on_resize) { m_on_resize = std::move(on_resize); }

	// The game is running: minimize; the game has exited: restore and bring forward.
	void minimize();
	void restore();

	// The page title bar: drag the window by the empty part of it, and its two buttons.
	void drag();
	void close();

private:
	static LRESULT CALLBACK window_proc(HWND window, UINT message, WPARAM wparam, LPARAM lparam);
	LRESULT handle_message(UINT message, WPARAM wparam, LPARAM lparam);
	void run_posted();

	HWND m_handle = nullptr;
	std::function<void(const RECT&)> m_on_resize;
	std::mutex m_mutex;
	std::deque<std::function<void()>> m_posted;
	bool m_accept_posts = true;
};
