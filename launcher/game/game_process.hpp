#pragma once

#include <Windows.h>
#include <filesystem>
#include <string>

namespace game_process {
	class c_process {
	public:
		c_process() = default;
		~c_process();
		c_process(const c_process&) = delete;
		c_process& operator=(const c_process&) = delete;

		bool create(const std::filesystem::path& executable, const std::wstring& arguments);
		bool load_library(const std::filesystem::path& dll, HANDLE stop, ULONGLONG deadline);
		bool start_initialize(const std::filesystem::path& dll, const void* params, size_t size, const char* export_name = "OrvexInitialize");
		bool wait_initialize(DWORD timeout_ms, DWORD expected_result, HANDLE stop);
		std::string wait(bool monitor_initialize);
		void terminate();
		HANDLE handle() const { return m_process; }
		DWORD id() const { return m_id; }

	private:
		void release_params();
		HANDLE m_process = nullptr;
		HANDLE m_initialize_thread = nullptr;
		DWORD m_id = 0;
		void* m_params = nullptr;
		size_t m_params_size = 0;
	};
}
