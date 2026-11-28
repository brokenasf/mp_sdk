#include "game/pe_exports.hpp"

#include <Psapi.h>

#include <algorithm>
#include <charconv>
#include <cstddef>
#include <cwchar>
#include <filesystem>
#include <optional>
#include <limits>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace {
	constexpr std::size_t max_export_string = 4096;
	constexpr std::size_t max_forwarders = 32;
	constexpr unsigned module_list_attempts = 8;
	constexpr DWORD max_module_path_chars = 32768;

	bool invalid_image()
	{
		SetLastError(ERROR_BAD_EXE_FORMAT);
		return false;
	}

	bool contains(std::uint64_t extent, std::uint64_t offset, std::uint64_t size)
	{
		return offset <= extent && size <= extent - offset;
	}

	class image_t {
	public:
		image_t(HANDLE process, const MODULEINFO& module)
			: m_process(process), m_base(reinterpret_cast<std::uintptr_t>(module.lpBaseOfDll)),
			  m_storage_size(module.SizeOfImage)
		{
			m_valid = initialize();
		}

		bool valid() const { return m_valid; }
		WORD machine() const { return m_machine; }
		std::uintptr_t base() const { return m_base; }

		std::optional<DWORD> export_rva(std::string_view name)
		{
			if (m_exports.VirtualAddress == 0 || m_exports.Size == 0) {
				SetLastError(ERROR_PROC_NOT_FOUND);
				return std::nullopt;
			}
			if (m_exports.Size < sizeof(IMAGE_EXPORT_DIRECTORY)
				|| !contains(m_image_size, m_exports.VirtualAddress, m_exports.Size)) {
				invalid_image();
				return std::nullopt;
			}
			IMAGE_EXPORT_DIRECTORY exports{};
			if (!m_valid || !read_rva(m_exports.VirtualAddress, &exports, sizeof(exports)))
				return std::nullopt;
			std::uint64_t ignored = 0;
			if (exports.NumberOfFunctions == 0 || exports.AddressOfFunctions == 0
				|| !rva_offset(exports.AddressOfFunctions, std::uint64_t(exports.NumberOfFunctions) * sizeof(DWORD), ignored)) {
				invalid_image();
				return std::nullopt;
			}

			DWORD index = 0;
			if (!name.empty() && name.front() == '#') {
				DWORD ordinal = 0;
				const auto parsed = std::from_chars(name.data() + 1, name.data() + name.size(), ordinal);
				if (parsed.ec != std::errc{} || parsed.ptr != name.data() + name.size()
					|| ordinal < exports.Base || ordinal - exports.Base >= exports.NumberOfFunctions) {
					SetLastError(ERROR_PROC_NOT_FOUND);
					return std::nullopt;
				}
				index = ordinal - exports.Base;
			}
			else {
				if (exports.NumberOfNames == 0) {
					SetLastError(ERROR_PROC_NOT_FOUND);
					return std::nullopt;
				}
				if (exports.AddressOfNames == 0 || exports.AddressOfNameOrdinals == 0
					|| !rva_offset(exports.AddressOfNames, std::uint64_t(exports.NumberOfNames) * sizeof(DWORD), ignored)
					|| !rva_offset(exports.AddressOfNameOrdinals, std::uint64_t(exports.NumberOfNames) * sizeof(WORD), ignored)) {
					invalid_image();
					return std::nullopt;
				}
				// The PE specification sorts the name pointer table lexically.
				DWORD first = 0, last = exports.NumberOfNames;
				bool found = false;
				while (first < last) {
					const DWORD middle = first + (last - first) / 2;
					DWORD name_rva = 0;
					std::string candidate;
					if (!read_rva(std::uint64_t(exports.AddressOfNames) + std::uint64_t(middle) * sizeof(DWORD), &name_rva, sizeof(name_rva))
						|| !read_string(name_rva, m_image_size, candidate))
						return std::nullopt;
					const int order = name.compare(candidate);
					if (order < 0)
						last = middle;
					else if (order > 0)
						first = middle + 1;
					else {
						WORD ordinal_index = 0;
						if (!read_rva(std::uint64_t(exports.AddressOfNameOrdinals) + std::uint64_t(middle) * sizeof(WORD),
							&ordinal_index, sizeof(ordinal_index)))
							return std::nullopt;
						index = ordinal_index;
						found = true;
						break;
					}
				}
				if (!found) {
					SetLastError(ERROR_PROC_NOT_FOUND);
					return std::nullopt;
				}
			}
			DWORD rva = 0;
			if (index >= exports.NumberOfFunctions) {
				invalid_image();
				return std::nullopt;
			}
			if (!read_rva(std::uint64_t(exports.AddressOfFunctions) + std::uint64_t(index) * sizeof(DWORD), &rva, sizeof(rva)))
				return std::nullopt;
			if (rva == 0) {
				SetLastError(ERROR_PROC_NOT_FOUND);
				return std::nullopt;
			}
			if (!rva_offset(rva, 1, ignored)) {
				invalid_image();
				return std::nullopt;
			}
			return rva;
		}

		bool forwarded(DWORD rva) const
		{
			return rva >= m_exports.VirtualAddress && std::uint64_t(rva) - m_exports.VirtualAddress < m_exports.Size;
		}

		bool forwarder(DWORD rva, std::string& name)
		{
			return read_string(rva, std::uint64_t(m_exports.VirtualAddress) + m_exports.Size, name);
		}

	private:
		bool read_raw(std::uint64_t offset, void* destination, std::size_t size)
		{
			if (!contains(m_storage_size, offset, size))
				return invalid_image();
			const auto address_limit = (std::numeric_limits<std::uintptr_t>::max)();
			if (offset > address_limit - m_base || size > address_limit - (m_base + offset))
				return invalid_image();
			SIZE_T count = 0;
			if (!ReadProcessMemory(m_process, reinterpret_cast<LPCVOID>(m_base + offset), destination, size, &count))
				return false;
			if (count != size) {
				SetLastError(ERROR_PARTIAL_COPY);
				return false;
			}
			return true;
		}

		template<class Optional>
		bool read_optional(std::uint64_t offset, WORD optional_size)
		{
			constexpr std::size_t minimum_size = offsetof(Optional, DataDirectory);
			Optional header{};
			if (optional_size < minimum_size)
				return invalid_image();
			if (!read_raw(offset, &header, minimum_size))
				return false;
			if (std::uint64_t(header.NumberOfRvaAndSizes) * sizeof(IMAGE_DATA_DIRECTORY) > optional_size - minimum_size)
				return invalid_image();
			m_image_size = header.SizeOfImage;
			m_headers_size = header.SizeOfHeaders;
			if (header.NumberOfRvaAndSizes > IMAGE_DIRECTORY_ENTRY_EXPORT
				&& !read_raw(offset + minimum_size, &m_exports, sizeof(m_exports)))
				return false;
			return true;
		}

		bool initialize()
		{
			IMAGE_DOS_HEADER dos{};
			if (!read_raw(0, &dos, sizeof(dos)))
				return false;
			if (dos.e_magic != IMAGE_DOS_SIGNATURE || dos.e_lfanew < static_cast<LONG>(sizeof(dos)))
				return invalid_image();
			DWORD signature = 0;
			IMAGE_FILE_HEADER coff{};
			WORD magic = 0;
			const auto nt = static_cast<std::uint64_t>(dos.e_lfanew);
			const auto optional = nt + sizeof(signature) + sizeof(coff);
			if (!read_raw(nt, &signature, sizeof(signature)) || !read_raw(nt + sizeof(signature), &coff, sizeof(coff))
				|| !read_raw(optional, &magic, sizeof(magic)))
				return false;
			if (signature != IMAGE_NT_SIGNATURE || coff.NumberOfSections == 0)
				return invalid_image();
			m_machine = coff.Machine;
			if (magic == IMAGE_NT_OPTIONAL_HDR32_MAGIC && coff.Machine == IMAGE_FILE_MACHINE_I386) {
				if (!read_optional<IMAGE_OPTIONAL_HEADER32>(optional, coff.SizeOfOptionalHeader))
					return false;
			}
			else if (magic == IMAGE_NT_OPTIONAL_HDR64_MAGIC && coff.Machine == IMAGE_FILE_MACHINE_AMD64) {
				if (!read_optional<IMAGE_OPTIONAL_HEADER64>(optional, coff.SizeOfOptionalHeader))
					return false;
			}
			else
				return invalid_image();
			const auto section_table = optional + coff.SizeOfOptionalHeader;
			const auto section_bytes = std::uint64_t(coff.NumberOfSections) * sizeof(IMAGE_SECTION_HEADER);
			if (m_image_size == 0 || m_headers_size == 0 || m_headers_size > m_image_size
				|| !contains(m_storage_size, 0, m_headers_size) || !contains(m_headers_size, section_table, section_bytes)
				|| m_image_size > m_storage_size)
				return invalid_image();
			m_sections.resize(coff.NumberOfSections);
			if (!read_raw(section_table, m_sections.data(), static_cast<std::size_t>(section_bytes)))
				return false;
			std::uint64_t previous_end = m_headers_size;
			for (const auto& section : m_sections) {
				const auto span = (std::max)(section.Misc.VirtualSize, section.SizeOfRawData);
				if (section.VirtualAddress < previous_end || !contains(m_image_size, section.VirtualAddress, span))
					return invalid_image();
				previous_end = std::uint64_t(section.VirtualAddress) + span;
			}
			return true;
		}

		bool rva_offset(std::uint64_t rva, std::uint64_t size, std::uint64_t& offset) const
		{
			if (!contains(m_image_size, rva, size))
				return false;
			if (contains(m_headers_size, rva, size)) {
				offset = rva;
				return true;
			}
			for (const auto& section : m_sections) {
				const auto span = (std::max)(section.Misc.VirtualSize, section.SizeOfRawData);
				if (rva >= section.VirtualAddress && contains(span, rva - section.VirtualAddress, size)) {
					offset = rva;
					return contains(m_storage_size, offset, size);
				}
			}
			return false;
		}

		bool read_rva(std::uint64_t rva, void* destination, std::size_t size)
		{
			std::uint64_t offset = 0;
			if (!rva_offset(rva, size, offset))
				return invalid_image();
			return read_raw(offset, destination, size);
		}

		bool read_string(DWORD rva, std::uint64_t end, std::string& text)
		{
			text.clear();
			for (std::uint64_t offset = rva; offset < end && text.size() < max_export_string; ++offset) {
				char value = 0;
				if (!read_rva(offset, &value, sizeof(value)))
					return false;
				if (value == '\0')
					return true;
				text.push_back(value);
			}
			return invalid_image();
		}

		HANDLE m_process = nullptr;
		std::uintptr_t m_base = 0;
		std::uint64_t m_storage_size = 0;
		DWORD m_image_size = 0, m_headers_size = 0;
		WORD m_machine = 0;
		IMAGE_DATA_DIRECTORY m_exports{};
		std::vector<IMAGE_SECTION_HEADER> m_sections;
		bool m_valid = false;
	};

	bool read_modules(HANDLE process, DWORD filter, std::vector<HMODULE>& modules)
	{
		modules.resize(64);
		for (unsigned attempt = 0; attempt < module_list_attempts; ++attempt) {
			const auto capacity = static_cast<DWORD>(modules.size() * sizeof(HMODULE));
			DWORD bytes = 0;
			if (!K32EnumProcessModulesEx(process, modules.data(), capacity, &bytes, filter))
				return false;
			modules.resize(bytes / sizeof(HMODULE));
			if (bytes <= capacity)
				return true;
		}
		SetLastError(ERROR_BAD_LENGTH);
		return false;
	}

	bool find_module(HANDLE process, const wchar_t* wanted, MODULEINFO& result)
	{
		if (!process || !wanted || !*wanted) {
			SetLastError(ERROR_INVALID_PARAMETER);
			return false;
		}

#ifdef _WIN64
		BOOL wow64 = FALSE;
		if (!IsWow64Process(process, &wow64))
			return false;
		// Request the guest module list in WOW64, where native support DLLs can
		// share a basename with the 32-bit modules used by the game.
		const DWORD filter = wow64 ? LIST_MODULES_32BIT : LIST_MODULES_64BIT;
		const WORD machine = wow64 ? IMAGE_FILE_MACHINE_I386 : IMAGE_FILE_MACHINE_AMD64;
#else
		constexpr DWORD filter = LIST_MODULES_DEFAULT;
		constexpr WORD machine = IMAGE_FILE_MACHINE_I386;
#endif
		std::vector<HMODULE> modules;
		if (!read_modules(process, filter, modules))
			return false;

		const std::filesystem::path wanted_path(wanted);
		const bool full_path = wanted_path.has_parent_path();
		const auto normalized = wanted_path.lexically_normal().wstring();
		std::vector<wchar_t> path_buffer(max_module_path_chars);
		DWORD error = ERROR_MOD_NOT_FOUND;
		for (const auto module : modules) {
			const DWORD length = full_path
				? K32GetModuleFileNameExW(process, module, path_buffer.data(), max_module_path_chars)
				: K32GetModuleBaseNameW(process, module, path_buffer.data(), max_module_path_chars);
			if (!length || length >= max_module_path_chars - 1)
				continue;

			std::wstring candidate(path_buffer.data(), length);
			if (full_path)
				candidate = std::filesystem::path(candidate).lexically_normal().wstring();
			if (_wcsicmp(candidate.c_str(), normalized.c_str()) != 0)
				continue;

			MODULEINFO info{};
			if (!K32GetModuleInformation(process, module, &info, sizeof(info))) {
				error = GetLastError();
				continue;
			}
			image_t image(process, info);
			if (!image.valid()) {
				error = GetLastError();
				continue;
			}
			if (image.machine() != machine)
				continue;

			result = info;
			SetLastError(ERROR_SUCCESS);
			return true;
		}
		SetLastError(error);
		return false;
	}
}

std::uintptr_t game_process::pe::remote_module(HANDLE process, const wchar_t* module_or_path)
{
	MODULEINFO info{};
	return find_module(process, module_or_path, info) ? reinterpret_cast<std::uintptr_t>(info.lpBaseOfDll) : 0;
}

std::uintptr_t game_process::pe::remote_export(HANDLE process, const wchar_t* module, const char* name)
{
	if (!process || !module || !*module || !name || !*name) {
		SetLastError(ERROR_INVALID_PARAMETER);
		return 0;
	}
	std::wstring current_module(module);
	std::string current_name(name);
	std::vector<std::pair<std::uintptr_t, std::string>> visited;
	WORD machine = 0;
	for (std::size_t depth = 0; depth < max_forwarders; ++depth) {
		MODULEINFO entry{};
		if (!find_module(process, current_module.c_str(), entry))
			return 0;
		image_t image(process, entry);
		if (!image.valid())
			return 0;
		if (machine && image.machine() != machine) {
			SetLastError(ERROR_BAD_EXE_FORMAT);
			return 0;
		}
		machine = image.machine();
		const auto key = std::make_pair(image.base(), current_name);
		if (std::find(visited.begin(), visited.end(), key) != visited.end()) {
			SetLastError(ERROR_CIRCULAR_DEPENDENCY);
			return 0;
		}
		visited.push_back(key);
		const auto rva = image.export_rva(current_name);
		if (!rva)
			return 0;
		if (!image.forwarded(*rva)) {
			if (*rva > (std::numeric_limits<std::uintptr_t>::max)() - image.base()) {
				invalid_image();
				return 0;
			}
			SetLastError(ERROR_SUCCESS);
			return image.base() + *rva;
		}
		std::string forward;
		if (!image.forwarder(*rva, forward))
			return 0;
		const auto dot = forward.rfind('.');
		if (dot == std::string::npos || dot == 0 || dot + 1 == forward.size()) {
			invalid_image();
			return 0;
		}
		current_module.clear();
		for (std::size_t i = 0; i < dot; ++i) {
			const auto value = static_cast<unsigned char>(forward[i]);
			if (value >= 128 || value == '/' || value == '\\' || value == ':') {
				invalid_image();
				return 0;
			}
			current_module.push_back(static_cast<wchar_t>(value));
		}
		if (std::filesystem::path(current_module).extension().empty())
			current_module += L".dll";
		current_name = forward.substr(dot + 1);
	}
	SetLastError(ERROR_CIRCULAR_DEPENDENCY);
	return 0;
}
