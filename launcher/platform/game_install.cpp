#include "platform/game_install.hpp"
#include "platform/download.hpp"
#include "platform/wide_text.hpp"

#include <nlohmann/json.hpp>
#include <zlib.h>

#include <algorithm>
#include <array>
#include <cwctype>
#include <fstream>
#include <map>
#include <set>
#include <stdexcept>
#include <vector>

namespace {
	namespace fs = std::filesystem;
	using nlohmann::json;
	using download::block_size;
	constexpr std::size_t manifest_limit = 64 * 1024 * 1024;
	constexpr std::size_t cache_limit = 16 * 1024 * 1024;
	constexpr std::uint64_t cache_minimum = 16 * 1024 * 1024;
	constexpr std::uint64_t file_limit = 1024ULL * 1024 * 1024 * 1024;
	const fs::path partial_name = L".orvex-download.part";
	const fs::path download_directory = L".orvex-download";

	using download::sha256;
	using download::source;

	struct entry {
		fs::path path;
		std::string hash;
		std::uint64_t size;
		std::uint64_t packed;
		bool install_if_missing = false;
	};

	struct disk_handle {
		HANDLE value;
		~disk_handle() { if (value != INVALID_HANDLE_VALUE) CloseHandle(value); }
	};

	class verification_cache {
	public:
		verification_cache(const fs::path& root, const fs::path& directory, bool full_check)
			: root_name(root.generic_u8string()), force(full_check)
		{
			if (directory.empty() || GetDriveTypeW(root.root_path().c_str()) == DRIVE_REMOTE)
				return;
			const disk_handle volume{ CreateFileW(root.c_str(), FILE_READ_ATTRIBUTES,
				FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr, OPEN_EXISTING,
				FILE_FLAG_BACKUP_SEMANTICS, nullptr) };
			wchar_t filesystem[16]{};
			if (volume.value == INVALID_HANDLE_VALUE || !GetVolumeInformationByHandleW(volume.value,
				nullptr, 0, nullptr, nullptr, nullptr, filesystem, static_cast<DWORD>(std::size(filesystem))) ||
				_wcsicmp(filesystem, L"NTFS") != 0)
				return;
			path = directory / L"verified-files.json";
			std::error_code error;
			if (fs::file_size(path, error) > cache_limit || error)
				return;
			std::ifstream input(path, std::ios::binary);
			auto data = json::parse(input, nullptr, false);
			if (data.is_object() && data.contains("version") && data["version"] == 1 &&
				data.contains("root") && data["root"] == root_name &&
				data.contains("files") && data["files"].is_object())
				files = std::move(data["files"]);
		}

		~verification_cache() { save(); }

		bool eligible(const entry& file) const
		{
			if (path.empty() || file.size < cache_minimum)
				return false;
			const auto extension = file.path.extension();
			return _wcsicmp(extension.c_str(), L".exe") != 0 && _wcsicmp(extension.c_str(), L".dll") != 0;
		}

		json fingerprint(HANDLE handle, const entry& file) const
		{
			FILE_ID_INFO id{};
			FILE_BASIC_INFO times{};
			if (!eligible(file) || handle == INVALID_HANDLE_VALUE ||
				!GetFileInformationByHandleEx(handle, FileIdInfo, &id, sizeof(id)) ||
				!GetFileInformationByHandleEx(handle, FileBasicInfo, &times, sizeof(times)) ||
				!times.LastWriteTime.QuadPart || !times.ChangeTime.QuadPart)
				return {};
			return json::array({ file.hash, file.size, id.VolumeSerialNumber,
				id.FileId.Identifier, times.LastWriteTime.QuadPart, times.ChangeTime.QuadPart });
		}

		bool contains(const entry& file, const json& stamp) const
		{
			if (force || stamp.is_null())
				return false;
			const auto found = files.find(file.path.generic_u8string());
			return found != files.end() && *found == stamp;
		}

		void record(const entry& file, const json& stamp)
		{
			if (stamp.is_null())
				return;
			auto& value = files[file.path.generic_u8string()];
			if (value != stamp) {
				value = stamp;
				dirty = true;
			}
		}

		void save() noexcept
		{
			if (!dirty)
				return;
			try {
				auto pending = path;
				pending += L".tmp";
				std::ofstream output(pending, std::ios::binary);
				output << json{ { "version", 1 }, { "root", root_name }, { "files", files } }.dump();
				output.close();
				if (output && MoveFileExW(pending.c_str(), path.c_str(), MOVEFILE_REPLACE_EXISTING))
					dirty = false;
				else
					DeleteFileW(pending.c_str());
			} catch (...) {
				// A cache write failure has no effect on the installed files.
			}
		}

	private:
		fs::path path;
		std::string root_name;
		json files = json::object();
		bool force;
		bool dirty = false;
	};

	int compare_paths(const fs::path& left, const fs::path& right)
	{
		return CompareStringOrdinal(left.c_str(), -1, right.c_str(), -1, TRUE);
	}

	struct path_less {
		bool operator()(const fs::path& left, const fs::path& right) const
		{
			return compare_paths(left, right) == CSTR_LESS_THAN;
		}
	};

	bool device_name(const std::wstring& component)
	{
		auto name = component.substr(0, component.find(L'.'));
		name.erase(name.find_last_not_of(L' ') + 1);
		for (auto& ch : name)
			if (ch >= L'a' && ch <= L'z')
				ch -= L'a' - L'A';
		return name == L"CON" || name == L"PRN" || name == L"AUX" || name == L"NUL" ||
			name == L"CONIN$" || name == L"CONOUT$" ||
			(name.size() == 4 && (name.compare(0, 3, L"COM") == 0 || name.compare(0, 3, L"LPT") == 0) &&
				std::wstring_view(L"0123456789¹²³").find(name.back()) != std::wstring_view::npos);
	}

	bool is_log(const fs::path& path)
	{
		const auto directory = path.parent_path();
		for (const auto& part : directory)
			if (_wcsicmp(part.c_str(), L"log") == 0 || _wcsicmp(part.c_str(), L"logs") == 0)
				return true;
		auto name = path.filename().native();
		std::transform(name.begin(), name.end(), name.begin(),
			[](wchar_t ch) { return static_cast<wchar_t>(std::towlower(ch)); });
		return path.has_extension() && (fs::path(name).extension() == L".log" || name.find(L".log.") != name.npos);
	}

	template<class Source>
	std::vector<entry> read_manifest(const Source& remote, bool require_executable)
	{
		std::string body;
		remote.get(remote.manifest_path, "install_manifest_missing", [&](char* data, DWORD count) {
			const auto received = body.size() + count;
			if (received > manifest_limit)
				throw game_install::manifest_error("manifest exceeds " + std::to_string(manifest_limit) +
					" bytes (received at least " + std::to_string(received) + " bytes)");
			body.append(data, count);
		});
		json parsed;
		try {
			parsed = json::parse(body);
		} catch (const json::parse_error& error) {
			throw game_install::manifest_error("invalid JSON at byte " + std::to_string(error.byte) +
				" of " + std::to_string(body.size()));
		}
		if (!parsed.is_object() || !parsed.contains("version") || parsed["version"] != 1)
			throw game_install::manifest_error("expected an object with manifest version 1");
		if (!parsed.contains("files") || !parsed["files"].is_array())
			throw game_install::manifest_error("missing or invalid files array");
		std::set<fs::path, path_less> paths;
		std::vector<entry> entries;
		std::size_t index = 0;
		for (const auto& item : parsed["files"]) {
			++index;
			if (!item.is_object() || !item.contains("path") || !item["path"].is_string() ||
				!item.contains("sha256") || !item["sha256"].is_string() ||
				!item.contains("size") || !item["size"].is_number_unsigned() ||
				!item.contains("compressed_size") || !item["compressed_size"].is_number_unsigned() ||
				!item.contains("compression") || item["compression"] != "zlib")
				throw game_install::manifest_error("entry " + std::to_string(index) + " has invalid file fields or compression");
			const auto& relative_name = item["path"].get_ref<const std::string&>();
			const auto name = text::to_wide(relative_name);
			entry file{ fs::path(name).make_preferred(), item["sha256"].get<std::string>(),
				item["size"].get<std::uint64_t>(), item["compressed_size"].get<std::uint64_t>() };
			if (name.empty() || name.front() == L'/' || name.back() == L'/' || name.find(L"//") != name.npos ||
				name.find_first_of(L"\\:\"<>|?*") != name.npos ||
				std::any_of(name.begin(), name.end(), [](wchar_t ch) { return ch < 32; }))
				throw game_install::manifest_error("entry " + std::to_string(index) + " has an invalid relative path");
			if (file.hash.size() != 64 || file.hash.find_first_not_of("0123456789abcdef") != file.hash.npos ||
				file.size > file_limit || !file.packed || file.packed > file_limit ||
				!item.contains("blob") || item["blob"] != "blobs/" + file.hash + ".zlib")
				throw game_install::manifest_error("invalid size, SHA-256 or blob for " + relative_name);
			for (const auto& component : file.path) {
				const auto& value = component.native();
				if (value.empty() || value.back() == L'.' || value.back() == L' ' || value.find(L'~') != value.npos ||
					device_name(value))
					throw game_install::manifest_error("invalid Windows path component in " + relative_name);
			}
			const auto first = *file.path.begin();
			if (compare_paths(first, partial_name) == CSTR_EQUAL || compare_paths(first, download_directory) == CSTR_EQUAL)
				throw game_install::manifest_error("reserved installer path: " + relative_name);
			if (is_log(file.path))
				continue;
			if (!paths.insert(file.path).second)
				throw game_install::manifest_error("duplicate file path: " + relative_name);
			file.install_if_missing = file.path.has_parent_path() && _wcsicmp(first.c_str(), L"plugins") == 0;
			entries.push_back(std::move(file));
		}
		if (require_executable && paths.find(fs::path(game_install::executable).make_preferred()) == paths.end())
			throw game_install::manifest_error("main executable is missing: " + game_install::executable.generic_u8string());
		for (const auto& file : entries)
			for (auto parent = file.path.parent_path(); !parent.empty(); parent = parent.parent_path())
				if (paths.find(parent) != paths.end())
					throw game_install::manifest_error("file path overlaps a directory: " + file.path.generic_u8string());
		return entries;
	}

	bool installed_plugin(const fs::path& path)
	{
		const auto attributes = GetFileAttributesW(path.c_str());
		if (attributes != INVALID_FILE_ATTRIBUTES) {
			if (attributes & (FILE_ATTRIBUTE_DIRECTORY | FILE_ATTRIBUTE_REPARSE_POINT))
				throw std::runtime_error("install_disk");
			return true;
		}
		const auto error = GetLastError();
		if (error != ERROR_FILE_NOT_FOUND && error != ERROR_PATH_NOT_FOUND)
			throw std::runtime_error("install_disk");
		return false;
	}

	fs::path target_path(const fs::path& root, const fs::path& relative)
	{
		auto path = root;
		for (const auto& component : relative) {
			path /= component;
			const auto flags = GetFileAttributesW(path.c_str());
			if (flags == INVALID_FILE_ATTRIBUTES) {
				const auto error = GetLastError();
				if (error != ERROR_FILE_NOT_FOUND && error != ERROR_PATH_NOT_FOUND)
					throw std::runtime_error("install_disk");
			} else if (flags & FILE_ATTRIBUTE_REPARSE_POINT) {
				throw std::runtime_error("install_disk");
			}
		}
		return path;
	}

	bool matches(const fs::path& path, const entry& file, verification_cache& cache,
		const std::function<void(std::uint64_t)>& advance)
	{
		const disk_handle input{ CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ,
			nullptr, OPEN_EXISTING, FILE_FLAG_SEQUENTIAL_SCAN | FILE_FLAG_OPEN_REPARSE_POINT, nullptr) };
		LARGE_INTEGER size{};
		FILE_ATTRIBUTE_TAG_INFO attributes{};
		if (input.value == INVALID_HANDLE_VALUE || !GetFileSizeEx(input.value, &size) ||
			static_cast<std::uint64_t>(size.QuadPart) != file.size ||
			!GetFileInformationByHandleEx(input.value, FileAttributeTagInfo, &attributes, sizeof(attributes)) ||
			(attributes.FileAttributes & (FILE_ATTRIBUTE_REPARSE_POINT | FILE_ATTRIBUTE_DIRECTORY))) {
			advance(file.size);
			return false;
		}
		const auto stamp = cache.fingerprint(input.value, file);
		if (cache.contains(file, stamp)) {
			advance(file.size);
			return true;
		}
		std::array<char, block_size> buffer;
		sha256 hash;
		std::uint64_t read = 0;
		while (read < file.size) {
			DWORD count = 0;
			const auto requested = static_cast<DWORD>(std::min<std::uint64_t>(buffer.size(), file.size - read));
			if (!ReadFile(input.value, buffer.data(), requested, &count, nullptr) || !count)
				break;
			hash.add(buffer.data(), count);
			read += count;
			advance(count);
		}
		advance(file.size - read);
		if (read != file.size || hash.finish() != file.hash)
			return false;
		cache.record(file, stamp);
		return true;
	}

	struct temporary_file {
		fs::path path;
		~temporary_file() { if (!path.empty()) DeleteFileW(path.c_str()); }
	};

	struct inflater {
		z_stream stream{};
		inflater()
		{
			if (inflateInit(&stream) != Z_OK)
				throw std::runtime_error("install_integrity");
		}
		~inflater() { inflateEnd(&stream); }
	};

	template<class Source>
	void fetch_blob(const Source& remote, const fs::path& path, const entry& file,
		const std::function<void(std::uint64_t)>& advance)
	{
		std::uint64_t received = 0, reported = 0;
		if (fs::exists(path)) {
			received = fs::file_size(path);
			if (received > file.packed) {
				fs::resize_file(path, 0);
				received = 0;
			}
		}
		const auto report = [&] {
			if (received > reported) {
				advance(received - reported);
				reported = received;
			}
		};
		report();
		const auto url = remote.base_path + L"blobs/" + text::to_wide(file.hash) + L".zlib";
		for (int attempt = 0; received < file.packed; ++attempt) {
			std::ofstream output(path, std::ios::binary | std::ios::app);
			if (!output)
				throw std::runtime_error("install_disk");
			try {
				remote.get(url, "install_blob_missing", [&](char* bytes, DWORD count) {
					if (count > file.packed - received) {
						output.close();
						DeleteFileW(path.c_str());
						throw std::runtime_error("install_integrity");
					}
					output.write(bytes, count);
					if (!output)
						throw std::runtime_error("install_disk");
					received += count;
					report();
				}, received, file.packed, [&] {
					output.close();
					if (!output)
						throw std::runtime_error("install_disk");
					output.open(path, std::ios::binary | std::ios::trunc);
					if (!output)
						throw std::runtime_error("install_disk");
					received = 0;
				});
				if (received != file.packed)
					throw download::network_error(ERROR_WINHTTP_CONNECTION_ERROR);
			} catch (const download::network_error& error) {
				output.close();
				if (!output)
					throw std::runtime_error("install_disk");
				if (attempt == 2 || (error.code != ERROR_WINHTTP_CONNECTION_ERROR &&
					error.code != ERROR_WINHTTP_TIMEOUT && error.code != ERROR_WINHTTP_CANNOT_CONNECT))
					throw;
				continue;
			}
			output.close();
			if (!output)
				throw std::runtime_error("install_disk");
		}
	}

	template<class Source>
	void restore(const Source& remote, const fs::path& target, const fs::path& partial, const entry& file,
		verification_cache& cache,
		const std::function<void(std::uint64_t)>& advance)
	{
		fs::create_directories(target.parent_path());
		const auto packed_path = target_path(partial.parent_path(), download_directory /
			(text::to_wide(file.hash) + L"-" + std::to_wstring(file.packed) + L".part"));
		fs::create_directories(packed_path.parent_path());
		fetch_blob(remote, packed_path, file, advance);
		const temporary_file packed{ packed_path };
		std::ifstream input(packed.path, std::ios::binary);
		if (!input)
			throw std::runtime_error("install_disk");
		if (!DeleteFileW(partial.c_str()) && GetLastError() != ERROR_FILE_NOT_FOUND)
			throw std::runtime_error("install_disk");
		const temporary_file temporary{ partial };
		std::ofstream output(temporary.path, std::ios::binary);
		if (!output)
			throw std::runtime_error("install_disk");
		inflater decode;
		sha256 hash;
		std::array<char, block_size> compressed;
		std::array<Bytef, block_size> buffer;
		std::uint64_t received = 0, written = 0;
		bool finished = false;
		while (received < file.packed) {
			const auto count = static_cast<DWORD>(std::min<std::uint64_t>(compressed.size(), file.packed - received));
			if (!input.read(compressed.data(), count))
				throw std::runtime_error("install_disk");
			if (finished)
				throw std::runtime_error("install_integrity");
			received += count;
			auto& stream = decode.stream;
			stream.next_in = reinterpret_cast<Bytef*>(compressed.data());
			stream.avail_in = count;
			do {
				stream.next_out = buffer.data();
				stream.avail_out = block_size;
				const auto status = inflate(&stream, Z_NO_FLUSH);
				const auto size = block_size - stream.avail_out;
				if ((status != Z_OK && status != Z_STREAM_END && status != Z_BUF_ERROR) ||
					size > file.size - written)
					throw std::runtime_error("install_integrity");
				if (status == Z_BUF_ERROR) {
					if (stream.avail_in)
						throw std::runtime_error("install_integrity");
					break;
				}
				output.write(reinterpret_cast<const char*>(buffer.data()), size);
				if (!output)
					throw std::runtime_error("install_disk");
				hash.add(buffer.data(), size);
				written += size;
				finished = status == Z_STREAM_END;
				if (finished && stream.avail_in)
					throw std::runtime_error("install_integrity");
			} while (!finished && (stream.avail_in || !stream.avail_out));
		}
		if (!finished || written != file.size || hash.finish() != file.hash)
			throw std::runtime_error("install_integrity");
		output.close();
		if (!output)
			throw std::runtime_error("install_disk");
		const disk_handle verified{ !file.install_if_missing && cache.eligible(file) ? CreateFileW(temporary.path.c_str(), FILE_READ_ATTRIBUTES,
			FILE_SHARE_READ | FILE_SHARE_DELETE, nullptr, OPEN_EXISTING, FILE_FLAG_OPEN_REPARSE_POINT, nullptr)
			: INVALID_HANDLE_VALUE };
		const DWORD move_flags = MOVEFILE_WRITE_THROUGH | (file.install_if_missing ? 0 : MOVEFILE_REPLACE_EXISTING);
		if (!MoveFileExW(temporary.path.c_str(), target.c_str(), move_flags)) {
			if (file.install_if_missing && installed_plugin(target))
				return;
			throw std::runtime_error("install_disk");
		}
		cache.record(file, cache.fingerprint(verified.value, file));
	}

	template<class Source>
	void repair_files(const fs::path& base, const Source& remote, const std::vector<const entry*>& entries,
		const char* package, verification_cache& cache, const game_install::progress& report)
	{
		std::uint64_t check_total = 0, download_total = 0, checked = 0, downloaded = 0;
		std::vector<const entry*> pending;
		for (const auto* file : entries)
			if (!file->install_if_missing)
				check_total += file->size;
		report(package, "checking", 0, check_total);
		for (const auto* file : entries) {
			const auto target = target_path(base, file->path);
			const auto installed = file->install_if_missing ? installed_plugin(target) : matches(target, *file, cache, [&](std::uint64_t count) {
				checked += count;
				report(package, "checking", checked, check_total);
			});
			if (!installed) {
				pending.push_back(file);
				download_total += file->packed;
			}
		}
		if (pending.empty())
			return;
		report(package, "restoring", 0, download_total);
		for (const auto* file : pending) {
			const auto target = target_path(base, file->path);
			if (file->install_if_missing && installed_plugin(target)) {
				downloaded += file->packed;
				report(package, "restoring", downloaded, download_total);
				continue;
			}
			restore(remote, target, base / partial_name, *file, cache, [&](std::uint64_t count) {
				downloaded += count;
				report(package, "restoring", downloaded, download_total);
			});
		}
	}

	template<class Source>
	void repair_packages(const fs::path& root, const Source& game, const std::vector<entry>& game_entries,
		const Source& multiplayer, const std::vector<entry>& multiplayer_entries,
		const fs::path& cache_directory, bool full_check, const game_install::progress& report)
	{
		std::vector<const entry*> game_plan, multiplayer_plan;
		std::map<fs::path, const entry*, path_less> paths;
		for (const auto& file : game_entries) {
			paths.emplace(file.path, &file);
			game_plan.push_back(&file);
		}
		for (const auto& file : multiplayer_entries) {
			const auto [existing, inserted] = paths.emplace(file.path, &file);
			if (inserted)
				multiplayer_plan.push_back(&file);
			else if (existing->second->hash != file.hash || existing->second->size != file.size)
				throw game_install::path_conflict(file.path.generic_u8string());
		}
		for (const auto& [path, file] : paths)
			for (auto parent = path.parent_path(); !parent.empty(); parent = parent.parent_path())
				if (paths.find(parent) != paths.end())
					throw game_install::path_conflict(path.generic_u8string());

		const auto base = fs::canonical(root);
		if (!fs::is_directory(base))
			throw std::runtime_error("install_disk");
		verification_cache cache(base, cache_directory, full_check);
		repair_files(base, game, game_plan, game_install::game_package, cache, report);
		cache.save();
		repair_files(base, multiplayer, multiplayer_plan, game_install::multiplayer_package, cache, report);
	}
}

void game_install::repair(const fs::path& root, const std::string& game_url,
	const std::string& multiplayer_url, const fs::path& cache_directory, bool full_check, const progress& report)
{
	report(game_package, "manifest", 0, 0);
	const source game(game_url);
	const auto game_entries = read_manifest(game, true);
	report(multiplayer_package, "manifest", 0, 0);
	const source multiplayer(multiplayer_url);
	const auto multiplayer_entries = read_manifest(multiplayer, false);
	repair_packages(root, game, game_entries, multiplayer, multiplayer_entries, cache_directory, full_check, report);
}
