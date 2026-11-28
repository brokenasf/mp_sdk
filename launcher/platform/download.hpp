#pragma once
#include "platform/cancellation.hpp"
#include "platform/wide_text.hpp"

#include <winhttp.h>

#include <array>
#include <atomic>
#include <cstdint>
#include <functional>
#include <stdexcept>

namespace download {
	inline constexpr DWORD block_size = 128 * 1024;

	struct network_error : std::runtime_error {
		explicit network_error(DWORD code = GetLastError())
			: std::runtime_error("download_failed"), code(code) {}
		DWORD code;
	};

	struct http_handle {
		HINTERNET value = nullptr;
		~http_handle() { if (value) WinHttpCloseHandle(value); }
	};

	class async_request {
	public:
		async_request() = default;
		async_request(const async_request&) = delete;
		async_request& operator=(const async_request&) = delete;

		~async_request()
		{
			// WinHTTP may still use the request context after the handle is closed.
			if (value && WinHttpCloseHandle(value) && m_callback_registered)
				WaitForSingleObject(m_closed.handle(), INFINITE);
		}

		void enable_callbacks()
		{
			DWORD_PTR context = reinterpret_cast<DWORD_PTR>(this);
			if (!WinHttpSetOption(value, WINHTTP_OPTION_CONTEXT_VALUE, &context, sizeof(context)) ||
				WinHttpSetStatusCallback(value, complete,
					WINHTTP_CALLBACK_FLAG_ALL_COMPLETIONS | WINHTTP_CALLBACK_FLAG_HANDLES, 0) ==
					WINHTTP_INVALID_STATUS_CALLBACK)
				throw network_error();
			m_callback_registered = true;
		}

		DWORD wait(BOOL started, const cancellation::event& stop) const
		{
			if (!started) {
				const auto error = GetLastError();
				stop.throw_if_signaled();
				throw network_error(error);
			}
			const HANDLE handles[] = {stop.handle(), m_completed.handle()};
			const auto result = WaitForMultipleObjects(2, handles, FALSE, INFINITE);
			if (result == WAIT_OBJECT_0) stop.throw_if_signaled();
			if (result != WAIT_OBJECT_0 + 1) throw network_error();
			if (const auto error = m_error.load()) throw network_error(error);
			return m_received.load();
		}

		HINTERNET value = nullptr;

	private:
		static void CALLBACK complete(HINTERNET, DWORD_PTR context, DWORD status, void* info, DWORD size)
		{
			if (!context) return;
			auto& request = *reinterpret_cast<async_request*>(context);
			switch (status) {
			case WINHTTP_CALLBACK_STATUS_HANDLE_CLOSING:
				request.m_closed.signal();
				return;
			case WINHTTP_CALLBACK_STATUS_REQUEST_ERROR:
				request.m_error = static_cast<const WINHTTP_ASYNC_RESULT*>(info)->dwError;
				break;
			case WINHTTP_CALLBACK_STATUS_READ_COMPLETE:
				request.m_received = size;
				break;
			case WINHTTP_CALLBACK_STATUS_SENDREQUEST_COMPLETE:
			case WINHTTP_CALLBACK_STATUS_HEADERS_AVAILABLE:
				break;
			default:
				return;
			}
			request.m_completed.signal();
		}

		cancellation::event m_completed{FALSE};
		cancellation::event m_closed;
		std::atomic<DWORD> m_error{0};
		std::atomic<DWORD> m_received{0};
		bool m_callback_registered = false;
	};

	class source {
	public:
		explicit source(const std::string& url, int manifest_timeout_ms = 0)
			: session{ WinHttpOpen(L"universal_mp Launcher/1.0", WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY,
				WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, WINHTTP_FLAG_ASYNC) },
			  manifest_timeout_ms(manifest_timeout_ms)
		{
			const auto address = text::to_wide(url);
			URL_COMPONENTS parts{};
			parts.dwStructSize = sizeof(parts);
			parts.dwHostNameLength = parts.dwUrlPathLength = parts.dwExtraInfoLength = DWORD(-1);
			parts.dwUserNameLength = parts.dwPasswordLength = DWORD(-1);
			if (!WinHttpCrackUrl(address.c_str(), 0, 0, &parts) || parts.nScheme != INTERNET_SCHEME_HTTPS ||
				!parts.dwHostNameLength || !parts.dwUrlPathLength || parts.dwExtraInfoLength ||
				parts.dwUserNameLength || parts.dwPasswordLength)
				throw std::runtime_error("catalog_invalid");
			if (!session.value || !WinHttpSetTimeouts(session.value, 10000, 10000, 15000, 15000))
				throw network_error();
			const std::wstring host(parts.lpszHostName, parts.dwHostNameLength);
			connection.value = WinHttpConnect(session.value, host.c_str(), parts.nPort, 0);
			if (!connection.value)
				throw network_error();
			manifest_path.assign(parts.lpszUrlPath, parts.dwUrlPathLength);
			base_path = manifest_path.substr(0, manifest_path.find_last_of(L'/') + 1);
		}

		void get(const std::wstring& path, const char* missing, const cancellation::event& stop,
			const std::function<void(char*, DWORD)>& consume) const
		{
			stop.throw_if_signaled();
			// Keep the read buffer alive until request closure and its final callback.
			std::array<char, block_size> bytes;
			async_request request;
			request.value = WinHttpOpenRequest(connection.value, L"GET", path.c_str(), nullptr,
				WINHTTP_NO_REFERER, WINHTTP_DEFAULT_ACCEPT_TYPES, WINHTTP_FLAG_SECURE);
			if (!request.value)
				throw network_error();
			if (manifest_timeout_ms && path == manifest_path && !WinHttpSetTimeouts(request.value,
				manifest_timeout_ms, manifest_timeout_ms, manifest_timeout_ms, manifest_timeout_ms))
				throw network_error();
			DWORD redirects = WINHTTP_OPTION_REDIRECT_POLICY_NEVER;
			if (!WinHttpSetOption(request.value, WINHTTP_OPTION_REDIRECT_POLICY, &redirects, sizeof(redirects)))
				throw network_error();
			request.enable_callbacks();
			request.wait(WinHttpSendRequest(request.value, L"Cache-Control: no-cache\r\n", DWORD(-1),
				WINHTTP_NO_REQUEST_DATA, 0, 0, reinterpret_cast<DWORD_PTR>(&request)), stop);
			request.wait(WinHttpReceiveResponse(request.value, nullptr), stop);
			DWORD status = 0, size = sizeof(status);
			if (!WinHttpQueryHeaders(request.value, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER,
				WINHTTP_HEADER_NAME_BY_INDEX, &status, &size, WINHTTP_NO_HEADER_INDEX))
				throw network_error();
			if (status == 404)
				throw std::runtime_error(missing);
			if (status != 200) throw network_error(status);
			for (;;) {
				const auto received = request.wait(WinHttpReadData(request.value, bytes.data(), block_size, nullptr), stop);
				if (!received)
					break;
				consume(bytes.data(), received);
			}
		}

		std::wstring manifest_path;
		std::wstring base_path;

	private:
		http_handle session;
		http_handle connection;
		int manifest_timeout_ms;
	};

}
