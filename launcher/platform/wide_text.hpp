#pragma once
#include <Windows.h>
#include <string>
#include <string_view>

namespace text {
	inline std::wstring to_wide(std::string_view value)
	{
		const auto size = static_cast<int>(value.size());
		const int length = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, value.data(), size, nullptr, 0);
		std::wstring result(length, L'\0');
		if (length)
			MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, value.data(), size, result.data(), length);
		return result;
	}

	inline std::string to_utf8(std::wstring_view value)
	{
		const auto size = static_cast<int>(value.size());
		const int length = WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, value.data(), size, nullptr, 0, nullptr, nullptr);
		std::string result(length, '\0');
		if (length)
			WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, value.data(), size, result.data(), length, nullptr, nullptr);
		return result;
	}
}
