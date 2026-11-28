#pragma once
#include "platform/wide_text.hpp"

#include <winhttp.h>

#include <array>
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

	class source {
	public:
		explicit source(const std::string& url, int manifest_timeout_ms = 0)
			: session{ WinHttpOpen(L"OrvexRP Launcher/1.0", WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY,
				WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0) },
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

		void get(const std::wstring& path, const char* missing, const std::function<void(char*, DWORD)>& consume) const
		{
			const http_handle request{ WinHttpOpenRequest(connection.value, L"GET", path.c_str(), nullptr,
				WINHTTP_NO_REFERER, WINHTTP_DEFAULT_ACCEPT_TYPES, WINHTTP_FLAG_SECURE) };
			if (!request.value)
				throw network_error();
			if (manifest_timeout_ms && path == manifest_path && !WinHttpSetTimeouts(request.value,
				manifest_timeout_ms, manifest_timeout_ms, manifest_timeout_ms, manifest_timeout_ms))
				throw network_error();
			DWORD redirects = WINHTTP_OPTION_REDIRECT_POLICY_NEVER;
			std::wstring headers = L"Cache-Control: no-cache\r\n";
			if (!WinHttpSetOption(request.value, WINHTTP_OPTION_REDIRECT_POLICY, &redirects, sizeof(redirects)) ||
				!WinHttpSendRequest(request.value, headers.c_str(), DWORD(-1),
					WINHTTP_NO_REQUEST_DATA, 0, 0, 0) || !WinHttpReceiveResponse(request.value, nullptr))
				throw network_error();
			DWORD status = 0, size = sizeof(status);
			if (!WinHttpQueryHeaders(request.value, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER,
				WINHTTP_HEADER_NAME_BY_INDEX, &status, &size, WINHTTP_NO_HEADER_INDEX))
				throw network_error();
			if (status == 404)
				throw std::runtime_error(missing);
			if (status != 200) throw network_error(status);
			std::array<char, block_size> bytes;
			for (;;) {
				DWORD received = 0;
				if (!WinHttpReadData(request.value, bytes.data(), block_size, &received))
					throw network_error();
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
