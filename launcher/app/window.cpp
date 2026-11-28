#include "app/window.hpp"

#include "app/log.hpp"

#include <dwmapi.h>

namespace {
	// Client area in DIPs; the page (web/launcher/ui) is laid out for exactly this size.
	constexpr int k_client_width = 1100;
	constexpr int k_client_height = 700;
	// No caption and no border; WS_SYSMENU and WS_MINIMIZEBOX keep Alt+F4 and minimizing by the taskbar button.
	constexpr DWORD k_style = WS_POPUP | WS_SYSMENU | WS_MINIMIZEBOX;
	constexpr UINT k_run_posted = WM_APP + 1;
	constexpr UINT_PTR k_startup_timeout = 1;
}

bool c_window::create(HINSTANCE instance)
{
	WNDCLASSEXW window_class{};
	window_class.cbSize = sizeof(window_class);
	window_class.lpfnWndProc = window_proc;
	window_class.hInstance = instance;
	window_class.hCursor = LoadCursorW(nullptr, IDC_ARROW);
	window_class.hbrBackground = static_cast<HBRUSH>(GetStockObject(BLACK_BRUSH));
	window_class.lpszClassName = k_class_name;
	if (!RegisterClassExW(&window_class)) {
		launcher_log::error("RegisterClassExW");
		return false;
	}

	const UINT dpi = GetDpiForSystem();
	RECT rect{ 0, 0, MulDiv(k_client_width, dpi, 96), MulDiv(k_client_height, dpi, 96) };
	AdjustWindowRectExForDpi(&rect, k_style, FALSE, 0, dpi);
	const int width = rect.right - rect.left;
	const int height = rect.bottom - rect.top;
	const int x = (GetSystemMetrics(SM_CXSCREEN) - width) / 2;
	const int y = (GetSystemMetrics(SM_CYSCREEN) - height) / 2;

	m_handle = CreateWindowExW(0, k_class_name, k_title, k_style, x, y, width, height, nullptr, nullptr, instance, this);
	if (!m_handle) {
		launcher_log::error("CreateWindowExW");
		return false;
	}
	// Windows 11 rounds the corners of a window without a frame only when asked; Windows 10 rejects the attribute.
	const DWM_WINDOW_CORNER_PREFERENCE corners = DWMWCP_ROUND;
	DwmSetWindowAttribute(m_handle, DWMWA_WINDOW_CORNER_PREFERENCE, &corners, sizeof(corners));
	SetTimer(m_handle, k_startup_timeout, 30000, nullptr);
	return true;
}

void c_window::show()
{
	KillTimer(m_handle, k_startup_timeout);
	if (!IsWindowVisible(m_handle))
		ShowWindow(m_handle, SW_SHOWNORMAL);
}

void c_window::post(std::function<void()> task)
{
	std::lock_guard lock(m_mutex);
	if (!m_accept_posts) return;
	m_posted.push_back(std::move(task));
	PostMessageW(m_handle, k_run_posted, 0, 0);
}

void c_window::minimize()
{
	ShowWindow(m_handle, SW_MINIMIZE);
}

void c_window::restore()
{
	ShowWindow(m_handle, SW_RESTORE);
	SetForegroundWindow(m_handle);
}

void c_window::drag()
{
	// The button is still down in the page: give the capture back and let Windows move the window as by its caption.
	POINT cursor{};
	GetCursorPos(&cursor);
	ReleaseCapture();
	PostMessageW(m_handle, WM_NCLBUTTONDOWN, HTCAPTION, MAKELPARAM(cursor.x, cursor.y));
}

void c_window::close()
{
	PostMessageW(m_handle, WM_CLOSE, 0, 0);
}

void c_window::run_posted()
{
	for (;;) {
		std::function<void()> task;
		{
			std::lock_guard lock(m_mutex);
			if (m_posted.empty())
				return;
			task = std::move(m_posted.front());
			m_posted.pop_front();
		}
		task();
	}
}

LRESULT CALLBACK c_window::window_proc(HWND window, UINT message, WPARAM wparam, LPARAM lparam)
{
	if (message == WM_NCCREATE) {
		const auto create = reinterpret_cast<CREATESTRUCTW*>(lparam);
		auto self = static_cast<c_window*>(create->lpCreateParams);
		self->m_handle = window;
		SetWindowLongPtrW(window, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(self));
	}
	auto self = reinterpret_cast<c_window*>(GetWindowLongPtrW(window, GWLP_USERDATA));
	return self ? self->handle_message(message, wparam, lparam) : DefWindowProcW(window, message, wparam, lparam);
}

LRESULT c_window::handle_message(UINT message, WPARAM wparam, LPARAM lparam)
{
	switch (message) {
	case k_run_posted:
		run_posted();
		return 0;
	case WM_TIMER:
		if (wparam == k_startup_timeout) {
			KillTimer(m_handle, k_startup_timeout);
			launcher_log::write("ERROR", "Launcher UI did not become ready.");
			MessageBoxW(m_handle, L"Launcher interface could not start (see launcher.log).", k_title, MB_OK | MB_ICONERROR);
			close();
			return 0;
		}
		break;
	case WM_SIZE:
		if (m_on_resize && wparam != SIZE_MINIMIZED) {
			RECT bounds{};
			GetClientRect(m_handle, &bounds);
			m_on_resize(bounds);
		}
		return 0;
	case WM_DPICHANGED: {
		const auto suggested = reinterpret_cast<const RECT*>(lparam);
		SetWindowPos(m_handle, nullptr, suggested->left, suggested->top, suggested->right - suggested->left,
			suggested->bottom - suggested->top, SWP_NOZORDER | SWP_NOACTIVATE);
		return 0;
	}
	case WM_DESTROY:
		{
			std::lock_guard lock(m_mutex);
			m_accept_posts = false;
			m_posted.clear();
		}
		PostQuitMessage(0);
		return 0;
	}
	return DefWindowProcW(m_handle, message, wparam, lparam);
}
