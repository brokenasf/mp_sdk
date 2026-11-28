#include "bridge/bridge.hpp"
#include "app/log.hpp"
#include "platform/settings.hpp"
#include "platform/launcher_update.hpp"
#include "app/webview_host.hpp"
#include "app/window.hpp"

#include <memory>
#include <string_view>
#include <utility>

#include <objbase.h>
#include <shellapi.h>

int WINAPI wWinMain(HINSTANCE instance, HINSTANCE, PWSTR arguments, int)
{
	if (const auto result = launcher_update::run_helper(arguments))
		return *result;
	const bool after_update = launcher_update::finish_restart(arguments);

	int argc = 0;
	const std::unique_ptr<wchar_t*, decltype(&LocalFree)> argv(
		CommandLineToArgvW(GetCommandLineW(), &argc), LocalFree);
	bool dev_mode = false;
	for (int i = 1; argv && i < argc; ++i) {
		if (std::wstring_view(argv.get()[i]) == L"-dev") {
			dev_mode = true;
			break;
		}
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
	launcher_log::write("INFO", dev_mode ? "Launcher started in -dev mode." : "Launcher started.");

	auto values = settings::load();

	if (FAILED(CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED))) {
		launcher_log::write("ERROR", "CoInitializeEx failed.");
		return 1;
	}

	c_window window;
	c_webview_host webview;
	c_bridge bridge(window, webview, std::move(values), after_update, dev_mode);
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

	launcher_log::write("INFO", "Launcher closed.");
	CoUninitialize();
	// Worker threads (Telegram download) may still post to the window: end the process here.
	ExitProcess(static_cast<UINT>(message.wParam));
}
