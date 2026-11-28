#pragma once

#include <Windows.h>

#include <string>

// launcher.log in the launcher data directory (settings::data_directory), started anew on every run. Any thread.
namespace launcher_log {
	void open();
	void write(const char* level, const std::string& message);
	void error(const char* action, DWORD error = GetLastError());
}
