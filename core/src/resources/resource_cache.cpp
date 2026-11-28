#include "resource_store.hpp"
#include "resource_io.hpp"

#include <mp/shared/types/ipv4.hpp>

#include <algorithm>
#include <array>
#include <cerrno>
#include <stdexcept>
#include <system_error>
#include <utility>
#include <vector>

#include <openssl/evp.h>
#include <openssl/rand.h>

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#else
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>
#endif

namespace mp::resource {
namespace {

namespace fs = std::filesystem;
constexpr std::size_t worker_queue_limit = 8;

std::string hex(const unsigned char* data, std::size_t size)
{
    constexpr auto alphabet = "0123456789abcdef";
    std::string result;
    result.reserve(size * 2);
    for (std::size_t i = 0; i < size; ++i) {
        result.push_back(alphabet[data[i] >> 4u]);
        result.push_back(alphabet[data[i] & 15u]);
    }
    return result;
}

#ifdef _WIN32
bool missing(DWORD code)
{
    return code == ERROR_FILE_NOT_FOUND || code == ERROR_PATH_NOT_FOUND;
}

class FileHandle {
public:
    explicit FileHandle(HANDLE value) : value_(value) {}
    ~FileHandle() { if (valid()) CloseHandle(value_); }
    FileHandle(const FileHandle&) = delete;
    FileHandle& operator=(const FileHandle&) = delete;
    FileHandle(FileHandle&& other) noexcept : value_(std::exchange(other.value_, INVALID_HANDLE_VALUE)) {}
    bool valid() const { return value_ != INVALID_HANDLE_VALUE; }
    HANDLE get() const { return value_; }

private:
    HANDLE value_;
};


#else
class FileHandle {
public:
    explicit FileHandle(int value) : value_(value) {}
    ~FileHandle() { if (valid()) close(value_); }
    FileHandle(const FileHandle&) = delete;
    FileHandle& operator=(const FileHandle&) = delete;
    FileHandle(FileHandle&& other) noexcept : value_(std::exchange(other.value_, -1)) {}
    bool valid() const { return value_ >= 0; }
    int get() const { return value_; }

private:
    int value_;
};


#endif

// Every component below the configured directory is opened relative to its
// verified parent. Windows denies delete sharing to pin directories while
// allowing the write access required to publish files inside them.
class Directory {
public:
    explicit Directory(const fs::path& root) : path_(fs::absolute(root).lexically_normal())
    {
        if (path_ != path_.root_path() && path_.filename().empty()) path_ = path_.parent_path();
#ifdef _WIN32
        auto current = path_.root_path();
        if (!pin(current)) return;
        for (const auto& component : path_.relative_path()) {
            if (component.empty()) continue;
            current /= component;
            if (!pin(current)) return;
        }
#else
        FileHandle file(open(path_.c_str(), O_RDONLY | O_DIRECTORY | O_CLOEXEC | O_NOFOLLOW));
        if (!file.valid()) {
            if (errno == ENOENT) return;
            io::fail(path_, "cannot open resource directory");
        }
        handles_.push_back(std::move(file));
#endif
        available_ = true;
    }

    bool available() const { return available_; }
    const fs::path& path() const { return path_; }

    bool enter(const fs::path& name, bool create = false)
    {
        const auto child = path_ / name;
#ifdef _WIN32
        if (create && !CreateDirectoryW(child.c_str(), nullptr) && GetLastError() != ERROR_ALREADY_EXISTS)
            io::fail(child, "cannot create cache directory");
        if (!pin(child)) return false;
#else
        if (create && mkdirat(descriptor(), name.c_str(), 0700) != 0 && errno != EEXIST)
            io::fail(child, "cannot create cache directory");
        FileHandle file(openat(descriptor(), name.c_str(), O_RDONLY | O_DIRECTORY | O_CLOEXEC | O_NOFOLLOW));
        if (!file.valid()) {
            if (errno == ENOENT) return false;
            io::fail(child, "cannot open resource directory");
        }
        handles_.push_back(std::move(file));
#endif
        path_ = child;
        return true;
    }

#ifndef _WIN32
    int descriptor() const { return handles_.back().get(); }
#endif

private:
#ifdef _WIN32
    bool pin(const fs::path& path)
    {
        FileHandle directory(CreateFileW(path.c_str(), FILE_LIST_DIRECTORY | FILE_READ_ATTRIBUTES,
            FILE_SHARE_READ | FILE_SHARE_WRITE,
            nullptr, OPEN_EXISTING, FILE_FLAG_BACKUP_SEMANTICS | FILE_FLAG_OPEN_REPARSE_POINT, nullptr));
        if (!directory.valid()) {
            if (missing(GetLastError())) return false;
            io::fail(path, "cannot open resource directory");
        }
        BY_HANDLE_FILE_INFORMATION info{};
        if (!GetFileInformationByHandle(directory.get(), &info) ||
            !(info.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) ||
            (info.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT))
            io::fail(path, "expected a directory without reparse points");
        handles_.push_back(std::move(directory));
        return true;
    }
#endif
    fs::path path_;
    std::vector<FileHandle> handles_;
    bool available_{};
};

#ifdef _WIN32
std::optional<std::string> read_bounded(const Directory& directory, const fs::path& name,
                                        std::uint32_t limit, bool single_link)
{
    const auto path = directory.path() / name;
    const FileHandle file(CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_DELETE, nullptr,
                                     OPEN_EXISTING, FILE_FLAG_OPEN_REPARSE_POINT, nullptr));
    if (!file.valid()) {
        if (missing(GetLastError())) return std::nullopt;
        io::fail(path, "cannot open file");
    }

    BY_HANDLE_FILE_INFORMATION info{};
    if (!GetFileInformationByHandle(file.get(), &info) ||
        info.dwFileAttributes & (FILE_ATTRIBUTE_DIRECTORY | FILE_ATTRIBUTE_REPARSE_POINT)) {
        io::fail(path, "expected a regular file");
    }
    if (single_link && info.nNumberOfLinks != 1) io::fail(path, "published files must have exactly one hard link");
    if (info.nFileSizeHigh != 0 || info.nFileSizeLow > limit) return std::nullopt;

    std::string bytes(info.nFileSizeLow, '\0');
    DWORD count{};
    if (!bytes.empty() &&
        (!ReadFile(file.get(), bytes.data(), info.nFileSizeLow, &count, nullptr) || count != info.nFileSizeLow)) {
        io::fail(path, "cannot read file");
    }
    char extra{};
    if (!ReadFile(file.get(), &extra, 1, &count, nullptr)) io::fail(path, "cannot read file");
    if (count != 0) return std::nullopt;
    return bytes;
}

bool write_exclusive(const Directory& directory, const fs::path& name, std::string_view bytes, bool& created)
{
    const auto path = directory.path() / name;
    const FileHandle file(CreateFileW(path.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_NEW,
                                     FILE_ATTRIBUTE_NORMAL, nullptr));
    if (!file.valid()) {
        if (GetLastError() == ERROR_FILE_EXISTS) return false;
        io::fail(path, "cannot create temporary file");
    }
    created = true;
    DWORD count{};
    if ((!bytes.empty() && (!WriteFile(file.get(), bytes.data(), static_cast<DWORD>(bytes.size()), &count, nullptr) ||
                            count != bytes.size())) ||
        !FlushFileBuffers(file.get())) io::fail(path, "cannot write temporary file");
    return true;
}
#else
ssize_t read_retry(int file, void* data, std::size_t size)
{
    ssize_t result{};
    do { result = read(file, data, size); } while (result < 0 && errno == EINTR);
    return result;
}

std::optional<std::string> read_bounded(const Directory& directory, const fs::path& name,
                                        std::uint32_t limit, bool single_link)
{
    const auto path = directory.path() / name;
    const FileHandle file(openat(directory.descriptor(), name.c_str(), O_RDONLY | O_CLOEXEC | O_NOFOLLOW | O_NONBLOCK));
    if (!file.valid()) {
        if (errno == ENOENT) return std::nullopt;
        io::fail(path, "cannot open file");
    }

    struct stat info{};
    if (fstat(file.get(), &info) != 0 || !S_ISREG(info.st_mode)) io::fail(path, "expected a regular file");
    if (single_link && info.st_nlink != 1) io::fail(path, "published files must have exactly one hard link");
    if (info.st_size < 0 || static_cast<std::uintmax_t>(info.st_size) > limit) return std::nullopt;

    std::string bytes(static_cast<std::size_t>(info.st_size), '\0');
    std::size_t offset{};
    while (offset < bytes.size()) {
        const auto count = read_retry(file.get(), bytes.data() + offset, bytes.size() - offset);
        if (count < 0) io::fail(path, "cannot read file");
        if (count == 0) return std::nullopt;
        offset += static_cast<std::size_t>(count);
    }

    char extra{};
    const auto count = read_retry(file.get(), &extra, 1);
    if (count < 0) io::fail(path, "cannot read file");
    if (count != 0) return std::nullopt;
    return bytes;
}

bool write_exclusive(const Directory& directory, const fs::path& name, std::string_view bytes, bool& created)
{
    const auto path = directory.path() / name;
    const FileHandle file(openat(directory.descriptor(), name.c_str(), O_WRONLY | O_CREAT | O_EXCL | O_CLOEXEC, 0600));
    if (!file.valid()) {
        if (errno == EEXIST) return false;
        io::fail(path, "cannot create temporary file");
    }
    created = true;
    while (!bytes.empty()) {
        const auto count = write(file.get(), bytes.data(), bytes.size());
        if (count < 0 && errno == EINTR) continue;
        if (count <= 0) io::fail(path, "cannot write temporary file");
        bytes.remove_prefix(static_cast<std::size_t>(count));
    }
    if (fsync(file.get()) != 0) io::fail(path, "cannot flush temporary file");
    return true;
}
#endif

class TemporaryFile {
public:
    TemporaryFile(const Directory& directory, std::string_view bytes) : directory_(directory)
    {
        for (int attempt = 0; attempt < 4; ++attempt) {
            std::array<unsigned char, 12> random{};
            if (RAND_bytes(random.data(), static_cast<int>(random.size())) != 1) {
                io::fail(directory_.path(), "cannot generate temporary file name");
            }
            name = ".download-" + hex(random.data(), random.size());
            bool created{};
            try {
                if (write_exclusive(directory_, name, bytes, created)) return;
            } catch (...) {
                if (created) remove();
                throw;
            }
        }
        io::fail(directory_.path(), "temporary file name collision");
    }

    ~TemporaryFile() { if (!name.empty()) remove(); }
    TemporaryFile(const TemporaryFile&) = delete;
    TemporaryFile& operator=(const TemporaryFile&) = delete;

    std::error_code publish(const fs::path& destination)
    {
        std::error_code error;
#ifdef _WIN32
        fs::rename(directory_.path() / name, directory_.path() / destination, error);
#else
        const auto directory = directory_.descriptor();
        if (renameat(directory, name.c_str(), directory, destination.c_str()) != 0)
            error = std::error_code(errno, std::generic_category());
#endif
        if (!error) name.clear();
        return error;
    }

private:
    void remove() const noexcept
    {
#ifdef _WIN32
        // The parent is pinned until the temporary file has been cleaned up.
        try {
            std::error_code error;
            fs::remove(directory_.path() / name, error);
        } catch (...) {
        }
#else
        unlinkat(directory_.descriptor(), name.c_str(), 0);
#endif
    }

    const Directory& directory_;
    fs::path name;
};

void validate_file(const File& file)
{
    if (!io::valid_digest(file.sha256) || file.size > max_file_bytes) {
        throw std::invalid_argument("invalid cache file metadata");
    }
}

} // namespace

namespace io {

[[noreturn]] void fail(const fs::path& path, std::string_view message)
{
    throw std::runtime_error(path.u8string() + ": " + std::string(message));
}

bool exists(const fs::path& path, fs::file_type required)
{
    std::error_code error;
    const auto status = fs::symlink_status(path, error);
    if (error == std::errc::no_such_file_or_directory || status.type() == fs::file_type::not_found) return false;
    if (error) fail(path, error.message());
    if (status.type() != required) fail(path, "unexpected file type or symbolic link");
#ifdef _WIN32
    const auto attrs = GetFileAttributesW(path.c_str());
    if (attrs == INVALID_FILE_ATTRIBUTES || attrs & FILE_ATTRIBUTE_REPARSE_POINT) {
        fail(path, "invalid file attributes or reparse point");
    }
#endif
    return true;
}

std::string read_file(const fs::path& path, std::uint32_t limit)
{
    const auto absolute = fs::absolute(path);
    return read_file(absolute.parent_path(), absolute.filename(), limit);
}

std::string read_file(const fs::path& root, const fs::path& relative, std::uint32_t limit, bool single_link)
{
    if (relative.has_root_path() || relative.filename().empty()) fail(relative, "expected a relative resource file");
    for (const auto& component : relative) {
        if (component == "." || component == "..") fail(relative, "invalid resource path component");
    }
    Directory directory(root);
    if (!directory.available()) fail(root, "resource directory is missing");
    for (const auto& component : relative.parent_path()) {
        if (!directory.enter(component)) fail(root / relative, "resource directory is missing");
    }
    auto bytes = read_bounded(directory, relative.filename(), limit, single_link);
    if (!bytes) fail(root / relative, "missing file, changed size or size limit exceeded");
    return std::move(*bytes);
}

std::string sha256(std::string_view bytes)
{
    std::array<unsigned char, 32> digest{};
    unsigned int size{};
    if (EVP_Digest(bytes.empty() ? "" : bytes.data(), bytes.size(), digest.data(), &size, EVP_sha256(), nullptr) != 1 ||
        size != digest.size()) throw std::runtime_error("cannot calculate SHA-256");
    return hex(digest.data(), digest.size());
}

bool valid_digest(std::string_view digest)
{
    return digest.size() == 64 && std::all_of(digest.begin(), digest.end(), [](char c) {
        return ('0' <= c && c <= '9') || ('a' <= c && c <= 'f');
    });
}

} // namespace io

Cache::Cache(fs::path root, std::string_view address, std::uint16_t port) : root_(std::move(root))
{
    if (root_.empty() || !is_ipv4_address(address) || port == 0) {
        throw std::invalid_argument("invalid resource cache location or endpoint");
    }
    host_ = root_ / (std::string(address) + "_" + std::to_string(port));
}

static std::optional<std::string> cached_bytes(const Directory& directory, const File& file)
{
    auto bytes = read_bounded(directory, fs::path(file.sha256), file.size, false);
    if (!bytes || bytes->size() != file.size || io::sha256(*bytes) != file.sha256) return std::nullopt;
    return bytes;
}

std::optional<std::string> Cache::read(const File& file) const
{
    validate_file(file);
    Directory directory(root_);
    if (!directory.available() || !directory.enter(host_.filename())) return std::nullopt;
    return cached_bytes(directory, file);
}

void Cache::store(const File& file, std::string_view bytes) const
{
    validate_file(file);
    const auto path = host_ / file.sha256;
    if (bytes.size() != file.size || io::sha256(bytes) != file.sha256) io::fail(path, "resource SHA-256 or size mismatch");

    std::error_code error;
    fs::create_directories(root_, error);
    if (error) io::fail(root_, error.message());
    Directory directory(root_);
    if (!directory.available() || !directory.enter(host_.filename(), true)) io::fail(host_, "cache directory is missing");
    if (cached_bytes(directory, file)) return;

    TemporaryFile temporary(directory, bytes);
    if (const auto published = temporary.publish(file.sha256); published && !cached_bytes(directory, file))
        io::fail(path, published.message());
}

Worker::Worker() : thread_([this] { run(); }) {}

Worker::~Worker()
{
    {
        std::lock_guard<std::mutex> lock(mutex_);
        stopping_ = true;
        work_ = {};
    }
    ready_.notify_one();
    thread_.join();
}

bool Worker::enqueue(std::function<void()> work)
{
    {
        std::lock_guard<std::mutex> lock(mutex_);
        if (stopping_ || work_.size() >= worker_queue_limit) return false;
        work_.push(std::move(work));
    }
    ready_.notify_one();
    return true;
}

void Worker::run()
{
    for (;;) {
        std::function<void()> work;
        {
            std::unique_lock<std::mutex> lock(mutex_);
            ready_.wait(lock, [this] { return stopping_ || !work_.empty(); });
            if (stopping_) return;
            work = std::move(work_.front());
            work_.pop();
        }
        work();
    }
}

} // namespace mp::resource
