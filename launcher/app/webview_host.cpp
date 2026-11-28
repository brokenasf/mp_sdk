#include "app/webview_host.hpp"

#include "app/log.hpp"
#include "platform/settings.hpp"
#include "platform/wide_text.hpp"
#include "app/window.hpp"

#include <Shlwapi.h>

#include <algorithm>
#include <string_view>

using Microsoft::WRL::Callback;
using Microsoft::WRL::ComPtr;

namespace {
	constexpr std::wstring_view k_allowed_prefix = L"https://launcher.local/";
	constexpr wchar_t k_ui_index[] = L"/index.html";
	constexpr wchar_t k_runtime_download[] = L"https://go.microsoft.com/fwlink/p/?LinkId=2124703";

	struct ui_resource {
		std::wstring_view path;
		WORD id;
		const wchar_t* content_type;
	};

	constexpr ui_resource ui_resources[] = {
#include "launcher_ui.inc"
	};

	void fail(HWND window, const wchar_t* message)
	{
		MessageBoxW(window, message, c_window::k_title, MB_OK | MB_ICONERROR);
		PostQuitMessage(1);
	}
}

bool c_webview_host::create(c_window& window, on_message_t on_message)
{
	m_window = &window;
	m_on_message = std::move(on_message);

	LPWSTR version = nullptr;
	if (FAILED(GetAvailableCoreWebView2BrowserVersionString(nullptr, &version)) || !version) {
		launcher_log::write("ERROR", "Microsoft Edge WebView2 Runtime is not installed.");
		if (MessageBoxW(window.handle(), L"Microsoft Edge WebView2 Runtime is not installed. Open the download page?",
			c_window::k_title, MB_YESNO | MB_ICONERROR) == IDYES)
			ShellExecuteW(nullptr, L"open", k_runtime_download, nullptr, nullptr, SW_SHOWNORMAL);
		PostQuitMessage(1);
		return false;
	}
	launcher_log::write("INFO", "WebView2 Runtime " + text::to_utf8(version));
	CoTaskMemFree(version);

	// Cookies, cache and local storage of the page stay in the launcher data directory, not next to the exe.
	const auto data_directory = settings::data_directory();
	const std::wstring user_data = data_directory.empty() ? std::wstring{} : (data_directory / L"webview").wstring();
	const HRESULT result = CreateCoreWebView2EnvironmentWithOptions(nullptr, user_data.empty() ? nullptr : user_data.c_str(),
		nullptr, Callback<ICoreWebView2CreateCoreWebView2EnvironmentCompletedHandler>(
			[this](HRESULT result, ICoreWebView2Environment* environment) -> HRESULT {
				if (m_closing) return S_OK;
				if (FAILED(result) || !environment) {
					launcher_log::error("CreateCoreWebView2Environment", static_cast<DWORD>(result));
					fail(m_window->handle(), L"WebView2 could not start (see launcher.log).");
					return S_OK;
				}
				m_environment = environment;
				return environment->CreateCoreWebView2Controller(m_window->handle(),
					Callback<ICoreWebView2CreateCoreWebView2ControllerCompletedHandler>(
						[this](HRESULT result, ICoreWebView2Controller* controller) -> HRESULT {
							if (m_closing) return S_OK;
							if (FAILED(result) || !controller) {
								launcher_log::error("CreateCoreWebView2Controller", static_cast<DWORD>(result));
								fail(m_window->handle(), L"WebView2 could not start (see launcher.log).");
								return S_OK;
							}
							on_controller(controller);
							return S_OK;
						}).Get());
			}).Get());
	if (FAILED(result)) {
		launcher_log::error("CreateCoreWebView2EnvironmentWithOptions", static_cast<DWORD>(result));
		fail(window.handle(), L"WebView2 could not start (see launcher.log).");
		return false;
	}
	return true;
}

void c_webview_host::close()
{
	m_closing = true;
	m_on_message = {};
	if (m_controller) m_controller->Close();
	m_webview.Reset();
	m_controller.Reset();
	m_environment.Reset();
}

void c_webview_host::on_controller(ICoreWebView2Controller* controller)
{
	m_controller = controller;
	m_controller->get_CoreWebView2(&m_webview);

	// No white flash before the page paints: the page background (palette.night of web/frontend/src/shared/brand, A R G B).
	ComPtr<ICoreWebView2Controller2> controller2;
	if (SUCCEEDED(m_controller.As(&controller2)))
		controller2->put_DefaultBackgroundColor({ 255, 14, 14, 14 });

	ComPtr<ICoreWebView2Settings> settings;
	if (SUCCEEDED(m_webview->get_Settings(&settings))) {
		settings->put_AreDefaultContextMenusEnabled(FALSE);
		settings->put_IsZoomControlEnabled(FALSE);
		settings->put_IsStatusBarEnabled(FALSE);
#ifdef NDEBUG
		settings->put_AreDevToolsEnabled(FALSE);
		ComPtr<ICoreWebView2Settings3> settings3;
		if (SUCCEEDED(settings.As(&settings3)))
			settings3->put_AreBrowserAcceleratorKeysEnabled(FALSE);
#endif
	}

	EventRegistrationToken token{};
	const auto ui_filter = std::wstring(k_allowed_prefix) + L"*";
	if (FAILED(m_webview->AddWebResourceRequestedFilter(ui_filter.c_str(), COREWEBVIEW2_WEB_RESOURCE_CONTEXT_ALL)) ||
		FAILED(m_webview->add_WebResourceRequested(Callback<ICoreWebView2WebResourceRequestedEventHandler>(
			[this](ICoreWebView2*, ICoreWebView2WebResourceRequestedEventArgs* args) {
				return serve_ui(args);
			}).Get(), &token))) {
		launcher_log::write("ERROR", "Could not register the embedded WebView2 interface.");
		fail(m_window->handle(), L"Launcher interface could not start (see launcher.log).");
		return;
	}

	m_webview->add_NavigationStarting(Callback<ICoreWebView2NavigationStartingEventHandler>(
		[](ICoreWebView2*, ICoreWebView2NavigationStartingEventArgs* args) -> HRESULT {
			LPWSTR uri = nullptr;
			if (SUCCEEDED(args->get_Uri(&uri)) && uri) {
				if (std::wstring_view(uri).rfind(k_allowed_prefix, 0) != 0)
					args->put_Cancel(TRUE);
				CoTaskMemFree(uri);
			}
			return S_OK;
		}).Get(), &token);

	m_webview->add_NewWindowRequested(Callback<ICoreWebView2NewWindowRequestedEventHandler>(
		[](ICoreWebView2*, ICoreWebView2NewWindowRequestedEventArgs* args) -> HRESULT {
			args->put_Handled(TRUE);
			return S_OK;
		}).Get(), &token);

	m_webview->add_WebMessageReceived(Callback<ICoreWebView2WebMessageReceivedEventHandler>(
		[this](ICoreWebView2*, ICoreWebView2WebMessageReceivedEventArgs* args) -> HRESULT {
			LPWSTR message = nullptr;
			if (SUCCEEDED(args->TryGetWebMessageAsString(&message)) && message) {
				const std::string json = text::to_utf8(message);
				CoTaskMemFree(message);
				if (m_on_message)
					m_on_message(json);
			}
			return S_OK;
		}).Get(), &token);

	RECT bounds{};
	GetClientRect(m_window->handle(), &bounds);
	resize(bounds);
	m_webview->Navigate((std::wstring(k_allowed_prefix) + (k_ui_index + 1)).c_str());
}

HRESULT c_webview_host::serve_ui(ICoreWebView2WebResourceRequestedEventArgs* args) const
{
	ComPtr<ICoreWebView2WebResourceRequest> request;
	LPWSTR uri = nullptr;
	if (FAILED(args->get_Request(&request)) || FAILED(request->get_Uri(&uri)) || !uri)
		return E_FAIL;
	const std::wstring address(uri);
	CoTaskMemFree(uri);
	if (address.rfind(k_allowed_prefix, 0) != 0)
		return S_OK;
	auto path = std::wstring_view(address).substr(k_allowed_prefix.size() - 1);
	path = path.substr(0, path.find(L'?'));
	if (path == L"/")
		path = k_ui_index;
	const auto item = std::find_if(std::begin(ui_resources), std::end(ui_resources),
		[path](const ui_resource& entry) { return entry.path == path; });

	ComPtr<IStream> stream;
	int status = 404;
	const wchar_t* reason = L"Not Found";
	std::wstring headers = L"Cache-Control: no-store\r\n";
	if (item != std::end(ui_resources)) {
		const auto resource = FindResourceW(nullptr, MAKEINTRESOURCEW(item->id), RT_RCDATA);
		const auto data = resource ? LoadResource(nullptr, resource) : nullptr;
		const auto bytes = data ? static_cast<const BYTE*>(LockResource(data)) : nullptr;
		if (!bytes)
			return E_FAIL;
		stream.Attach(SHCreateMemStream(bytes, SizeofResource(nullptr, resource)));
		if (!stream)
			return E_OUTOFMEMORY;
		status = 200;
		reason = L"OK";
		headers += L"Content-Type: ";
		headers += item->content_type;
		headers += L"\r\n";
	}
	ComPtr<ICoreWebView2WebResourceResponse> response;
	const auto result = m_environment->CreateWebResourceResponse(stream.Get(), status, reason, headers.c_str(), &response);
	return FAILED(result) ? result : args->put_Response(response.Get());
}

void c_webview_host::show()
{
	m_window->show();
	const auto result = m_controller->put_IsVisible(TRUE);
	if (FAILED(result)) {
		launcher_log::error("Show WebView2 controller", static_cast<DWORD>(result));
		fail(m_window->handle(), L"Launcher interface could not start (see launcher.log).");
	}
}

void c_webview_host::post(const std::string& json)
{
	if (m_webview)
		m_webview->PostWebMessageAsJson(text::to_wide(json).c_str());
}

void c_webview_host::resize(const RECT& bounds)
{
	if (m_controller)
		m_controller->put_Bounds(bounds);
}
