#include "platform/launcher_update.hpp"
#include "platform/download.hpp"

#include <nlohmann/json.hpp>

#include <array>
#include <charconv>
#include <cstddef>
#include <filesystem>
#include <fstream>
#include <vector>

namespace {
	namespace fs = std::filesystem;
	using nlohmann::json;
	using download::block_size;
	using download::sha256;

	constexpr wchar_t helper_suffix[] = L".orvex-update.exe";
	constexpr wchar_t apply_flag[] = L"--orvex-apply-update=";
	constexpr wchar_t finish_flag[] = L"--orvex-finish-update=";
	constexpr char absent[] = "launcher_update_missing";
	constexpr std::uint64_t max_payload = 64 * 1024 * 1024;
	constexpr std::size_t max_manifest = 4096;
	constexpr DWORD update_timeout = 30000;
	constexpr int manifest_timeout_ms = 3000;

	struct handle {
		HANDLE value = nullptr;
		~handle() { if (value) CloseHandle(value); }
	};

	fs::path executable_path()
	{
		wchar_t buffer[32768];
		const auto size = GetModuleFileNameW(nullptr, buffer, static_cast<DWORD>(std::size(buffer)));
		return size && size < std::size(buffer) ? fs::path(std::wstring_view(buffer, size)) : fs::path{};
	}

	struct update_paths {
		explicit update_paths(const fs::path& path)
			: installed(path), staged(path.wstring() + L".orvex-new"),
			  backup(path.wstring() + L".orvex-backup"), helper(path.wstring() + helper_suffix) {}

		fs::path installed, staged, backup, helper;
	};

	bool valid_hash(const std::string& hash)
	{
		return hash.size() == 64 && hash.find_first_not_of("0123456789abcdef") == hash.npos;
	}

	std::string file_hash(const fs::path& path)
	{
		std::ifstream input(path, std::ios::binary);
		if (!input)
			throw std::runtime_error("launcher_update_failed");
		sha256 hash;
		std::array<char, block_size> bytes;
		while (input.read(bytes.data(), bytes.size()) || input.gcount())
			hash.add(bytes.data(), static_cast<ULONG>(input.gcount()));
		if (!input.eof() || input.bad())
			throw std::runtime_error("launcher_update_failed");
		return hash.finish();
	}

	void remove_if_exists(const fs::path& path)
	{
		if (!DeleteFileW(path.c_str()) && GetLastError() != ERROR_FILE_NOT_FOUND)
			throw std::runtime_error("launcher_update_failed");
	}

	template<class Source>
	std::string stage_payload(const Source& remote, const update_paths& paths, const launcher_update::progress& report)
	{
		std::string body;
		try {
			remote.get(remote.manifest_path, absent, [&](char* data, DWORD size) {
				if (body.size() + size > max_manifest)
					throw std::runtime_error("launcher_update_failed");
				body.append(data, size);
			});
		} catch (const download::network_error& error) {
			throw launcher_update::check_unavailable(error.code);
		} catch (const std::runtime_error& error) {
			if (std::string_view(error.what()) == absent)
				return {};
			throw;
		}
		const auto manifest = json::parse(body, nullptr, false);
		if (!manifest.is_object() || !manifest.contains("version") || !manifest["version"].is_number_unsigned() ||
			manifest["version"] == 0 ||
			!manifest.contains("sha256") || !manifest["sha256"].is_string() ||
			!manifest.contains("size") || !manifest["size"].is_number_unsigned())
			throw std::runtime_error("launcher_update_failed");
		const auto hash = manifest["sha256"].get<std::string>();
		const auto total = manifest["size"].get<std::uint64_t>();
		if (!valid_hash(hash) || !total || total > max_payload)
			throw std::runtime_error("launcher_update_failed");
		if (file_hash(paths.installed) == hash)
			return {};

		remove_if_exists(paths.staged);
		try {
			std::ofstream output(paths.staged, std::ios::binary);
			if (!output)
				throw std::runtime_error("launcher_update_failed");
			sha256 downloaded_hash;
			std::uint64_t done = 0;
			report(0, total);
			remote.get(remote.base_path + L"launcher.exe", "launcher_update_failed", [&](char* bytes, DWORD size) {
				if (size > total - done)
					throw std::runtime_error("launcher_update_failed");
				output.write(bytes, size);
				if (!output)
					throw std::runtime_error("launcher_update_failed");
				downloaded_hash.add(bytes, size);
				done += size;
				report(done, total);
			});
			output.close();
			if (!output || done != total || downloaded_hash.finish() != hash)
				throw std::runtime_error("launcher_update_failed");
		} catch (...) {
			DeleteFileW(paths.staged.c_str());
			throw;
		}
		return hash;
	}

	bool start_process(const fs::path& executable, const std::wstring& args, STARTUPINFOW& startup,
		DWORD flags = 0, BOOL inherit = FALSE)
	{
		auto command_line = L"\"" + executable.wstring() + L"\" " + args;
		PROCESS_INFORMATION process{};
		if (!CreateProcessW(executable.c_str(), command_line.data(), nullptr, nullptr, inherit, flags,
			nullptr, executable.parent_path().c_str(), &startup, &process))
			return false;
		CloseHandle(process.hThread);
		CloseHandle(process.hProcess);
		return true;
	}

	template<class Restart>
	bool replace_and_restart(const update_paths& paths, const Restart& restart)
	{
		remove_if_exists(paths.backup);
		if (!CopyFileW(paths.installed.c_str(), paths.backup.c_str(), TRUE))
			return false;
		if (!MoveFileExW(paths.staged.c_str(), paths.installed.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH))
			return false;
		if (restart())
			return true;
		MoveFileExW(paths.backup.c_str(), paths.installed.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH);
		return false;
	}

	std::uintptr_t number(std::wstring_view input)
	{
		const auto bytes = text::to_utf8(input);
		std::uintptr_t value = 0;
		const auto parsed = std::from_chars(bytes.data(), bytes.data() + bytes.size(), value);
		return parsed.ec == std::errc{} && parsed.ptr == bytes.data() + bytes.size() ? value : 0;
	}
}

std::string launcher_update::stage(const std::string& manifest_url, const progress& report)
{
	if (manifest_url.empty())
		return {};
	const auto current = executable_path();
	if (current.empty())
		throw std::runtime_error("launcher_update_failed");
	return stage_payload(download::source(manifest_url, manifest_timeout_ms), update_paths(current), report);
}

bool launcher_update::start_helper(const std::string& hash)
{
	const auto current = executable_path();
	if (current.empty() || !valid_hash(hash))
		return false;
	const update_paths paths(current);
	DeleteFileW(paths.helper.c_str());
	if (!CopyFileW(current.c_str(), paths.helper.c_str(), TRUE))
		return false;

	handle parent;
	if (!DuplicateHandle(GetCurrentProcess(), GetCurrentProcess(), GetCurrentProcess(),
		&parent.value, SYNCHRONIZE, TRUE, 0))
		return false;
	SIZE_T bytes = 0;
	InitializeProcThreadAttributeList(nullptr, 1, 0, &bytes);
	std::vector<std::byte> storage(bytes);
	STARTUPINFOEXW startup{};
	startup.StartupInfo.cb = sizeof(startup);
	startup.lpAttributeList = reinterpret_cast<LPPROC_THREAD_ATTRIBUTE_LIST>(storage.data());
	if (!InitializeProcThreadAttributeList(startup.lpAttributeList, 1, 0, &bytes))
		return false;
	const auto helper_args = std::wstring(apply_flag) +
		std::to_wstring(reinterpret_cast<std::uintptr_t>(parent.value)) + L":" + text::to_wide(hash);
	const bool started = UpdateProcThreadAttribute(startup.lpAttributeList, 0, PROC_THREAD_ATTRIBUTE_HANDLE_LIST,
		&parent.value, sizeof(parent.value), nullptr, nullptr) &&
		start_process(paths.helper, helper_args, startup.StartupInfo, EXTENDED_STARTUPINFO_PRESENT, TRUE);
	DeleteProcThreadAttributeList(startup.lpAttributeList);
	if (!started)
		DeleteFileW(paths.helper.c_str());
	return started;
}

std::optional<int> launcher_update::run_helper(std::wstring_view arguments)
{
	if (arguments.rfind(apply_flag, 0) != 0)
		return std::nullopt;
	arguments.remove_prefix(std::size(apply_flag) - 1);
	const auto separator = arguments.find(L':');
	auto name = executable_path().wstring();
	constexpr auto suffix_length = std::size(helper_suffix) - 1;
	if (separator == arguments.npos || name.size() <= suffix_length ||
		name.compare(name.size() - suffix_length, suffix_length, helper_suffix) != 0)
		return 1;
	const handle parent{ reinterpret_cast<HANDLE>(number(arguments.substr(0, separator))) };
	const auto hash = text::to_utf8(arguments.substr(separator + 1));
	if (!parent.value || !valid_hash(hash) || WaitForSingleObject(parent.value, update_timeout) != WAIT_OBJECT_0)
		return 1;
	name.resize(name.size() - suffix_length);
	const update_paths paths{ fs::path(name) };
	const auto restart = [&] {
		STARTUPINFOW startup{};
		startup.cb = sizeof(startup);
		return start_process(paths.installed, std::wstring(finish_flag) + std::to_wstring(GetCurrentProcessId()), startup);
	};
	try {
		if (file_hash(paths.staged) == hash && replace_and_restart(paths, restart))
			return 0;
	} catch (const std::exception&) {
	}
	restart();
	return 1;
}

bool launcher_update::finish_restart(std::wstring_view arguments)
{
	if (arguments.rfind(finish_flag, 0) != 0)
		return false;
	const auto pid = number(arguments.substr(std::size(finish_flag) - 1));
	const auto current = executable_path();
	if (!pid || pid > MAXDWORD || current.empty())
		return false;
	const handle helper{ OpenProcess(SYNCHRONIZE, FALSE, static_cast<DWORD>(pid)) };
	if (helper.value)
		WaitForSingleObject(helper.value, 5000);
	DeleteFileW(update_paths(current).helper.c_str());
	return true;
}
