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
		using game_launch::test_cancellation;
		auto cancel = test_cancellation::none;
		if (argc == 8) {
			const std::wstring_view option(argv.get()[7]);
			if (option == L"--cancel-staging") cancel = test_cancellation::staging;
			else if (option == L"--cancel-startup") cancel = test_cancellation::startup;
			else if (option == L"--cancel-after-load") cancel = test_cancellation::loaded;
			else return 2;
		} else if (argc != 7) return 2;
		const auto port_text = text::to_utf8(argv.get()[5]);
		unsigned port = 0;
		const auto parsed = std::from_chars(port_text.data(), port_text.data() + port_text.size(), port);
		if (parsed.ec != std::errc{} || parsed.ptr != port_text.data() + port_text.size()) return 2;
		return game_launch::run_test(argv.get()[2], argv.get()[3], text::to_utf8(argv.get()[4]), port, text::to_utf8(argv.get()[6]), cancel);
	}
	std::filesystem::path fixture_catalog;
	if (argv && argc > 1 && std::wstring_view(argv.get()[1]) == L"--sdk-launch-ui-test") {
#ifdef MP_LAUNCHER_TEST_HOOKS
		if (argc != 3) return 2;
		fixture_catalog = argv.get()[2];
		if (!fixture_catalog.is_absolute()) return 2;
		settings::set_test_data_directory(fixture_catalog.parent_path() / L"launcher-test");
#else
		return 2;
#endif
	}

	SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
	std::unique_ptr<void, decltype(&CloseHandle)> instance_mutex(nullptr, CloseHandle);
	if (fixture_catalog.empty()) {
		instance_mutex.reset(CreateMutexW(nullptr, FALSE, L"Local\\universal_mp.Launcher"));
		if (!instance_mutex) return 1;
		if (GetLastError() == ERROR_ALREADY_EXISTS) {
			if (const HWND window = FindWindowW(c_window::k_class_name, nullptr); window && IsWindowVisible(window)) {
				ShowWindow(window, SW_RESTORE);
				SetForegroundWindow(window);
			}
			return 0;
		}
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
	c_bridge bridge(window, webview, std::move(values), std::move(fixture_catalog));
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

	bridge.shutdown();
	webview.close();
	launcher_log::write("INFO", "Launcher closed.");
	CoUninitialize();
	return static_cast<int>(message.wParam);
}
