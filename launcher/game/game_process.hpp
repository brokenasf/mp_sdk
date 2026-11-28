#pragma once

#include <Windows.h>
#include <filesystem>

namespace game_process {
	class c_process {
	public:
		c_process() = default;
		~c_process();
		c_process(const c_process&) = delete;
		c_process& operator=(const c_process&) = delete;

		bool create(const std::filesystem::path& executable, wchar_t* environment);
		bool load_library(const std::filesystem::path& dll, HANDLE stop, ULONGLONG deadline);
        void keep_running() noexcept { m_terminate_on_close = false; }
        HANDLE handle() const { return m_process; }

    private:
        void terminate();
        HANDLE m_process = nullptr;
        bool m_terminate_on_close = true;
    };
}
