#include "bridge/bridge.hpp"
#include "app/log.hpp"
#include "platform/settings.hpp"
#include "game/game_launch.hpp"
#include "app/webview_host.hpp"
#include "app/window.hpp"

#include <charconv>
#include <memory>
#include "platform/wide_text.hpp"
#include <string_view>
#include <utility>

#include <objbase.h>
#include <shellapi.h>

int WINAPI wWinMain(HINSTANCE instance, HINSTANCE, PWSTR, int)
{
	int argc = 0;
	const std::unique_ptr<wchar_t*, decltype(&LocalFree)> argv(
		CommandLineToArgvW(GetCommandLineW(), &argc), LocalFree);
	if (argv && argc > 1 && std::wstring_view(argv.get()[1]) == L"--sdk-launch-test") {
		const bool cancel_staging = argc == 7 && std::wstring_view(argv.get()[6]) == L"--cancel-staging";
		if (argc != 6 && !cancel_staging) return 2;
		const auto port_text = text::to_utf8(argv.get()[5]);
		unsigned port = 0;
		const auto parsed = std::from_chars(port_text.data(), port_text.data() + port_text.size(), port);
		if (parsed.ec != std::errc{} || parsed.ptr != port_text.data() + port_text.size()) return 2;
		return game_launch::run_test(argv.get()[2], argv.get()[3], text::to_utf8(argv.get()[4]), port, cancel_staging);
	}

	SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
	const HANDLE instance_mutex = CreateMutexW(nullptr, FALSE, L"Local\\OrvexRP.Launcher");
	if (!instance_mutex)
		return 1;
	if (GetLastError() == ERROR_ALREADY_EXISTS) {
		if (const HWND window = FindWindowW(c_window::k_class_name, nullptr); window && IsWindowVisible(window)) {
			ShowWindow(window, SW_RESTORE);
			SetForegroundWindow(window);
		}
		CloseHandle(instance_mutex);
		return 0;
	}
	launcher_log::open();
	launcher_log::write("INFO", "Launcher started.");

	auto values = settings::load();

	if (FAILED(CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED))) {
		launcher_log::write("ERROR", "CoInitializeEx failed.");
		return 1;
	}

	c_window window;
	c_webview_host webview;
	c_bridge bridge(window, webview, std::move(values));
	if (!window.create(instance)) {
		CoUninitialize();
		return 1;
	}
	window.set_on_resize([&webview](const RECT& bounds) { webview.resize(bounds); });
	webview.create(window, [&bridge](const std::string& json) { bridge.on_message(json); });

	MSG message{};
	while (GetMessageW(&message, nullptr, 0, 0) > 0) {
		TranslateMessage(&message);
		DispatchMessageW(&message);
	}

	bridge.finish_launch_on_close();
	launcher_log::write("INFO", "Launcher closed.");
	CoUninitialize();
	// Worker threads (Telegram download) may still post to the window: end the process here.
	ExitProcess(static_cast<UINT>(message.wParam));
}
