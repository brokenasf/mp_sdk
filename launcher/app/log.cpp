#include "app/log.hpp"

#include "platform/settings.hpp"

#include <fstream>
#include <iomanip>
#include <mutex>
#include <sstream>

namespace {
	std::mutex g_mutex;
	std::ofstream g_file;
}

void launcher_log::open()
{
	const auto directory = settings::data_directory();
	if (directory.empty())
		return;
	std::lock_guard lock(g_mutex);
	g_file.open(directory / L"launcher.log", std::ios::trunc);
}

void launcher_log::write(const char* level, const std::string& message)
{
	SYSTEMTIME now{};
	GetLocalTime(&now);
	std::lock_guard lock(g_mutex);
	if (!g_file)
		return;
	g_file << '[' << std::setfill('0') << std::setw(2) << now.wHour << ':' << std::setw(2) << now.wMinute << ':'
		<< std::setw(2) << now.wSecond << "] [" << level << "] " << message << std::endl;
}

void launcher_log::error(const char* action, DWORD error)
{
	std::ostringstream message;
	message << action << " failed; Win32=0x" << std::uppercase << std::hex << error;
	write("ERROR", message.str());
}
