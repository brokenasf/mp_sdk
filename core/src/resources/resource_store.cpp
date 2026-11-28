#include "resource_store.hpp"
#include "resource_io.hpp"

#include "protocol/utf8.hpp"

#include <algorithm>
#include <array>
#include <initializer_list>
#include <iterator>
#include <limits>
#include <map>
#include <nlohmann/json.hpp>
#include <set>
#include <stdexcept>

namespace mp::resource {
namespace {

namespace fs = std::filesystem;
using Json = nlohmann::json;
using Names = std::set<std::string>;
constexpr auto max_document_bytes = 128 * 1024;
constexpr std::size_t max_name_bytes = 64;
constexpr std::size_t max_path_bytes = 240;
constexpr std::size_t max_json_depth = 12;

[[noreturn]] void invalid(std::string message)
{
    throw std::runtime_error(std::move(message));
}

bool between(char c, char first, char last) { return first <= c && c <= last; }
bool digit(char c) { return between(c, '0', '9'); }
bool lower(char c) { return between(c, 'a', 'z'); }
bool alpha(char c) { return lower(c) || between(c, 'A', 'Z'); }

std::string fold(std::string_view text)
{
    std::string result(text);
    for (auto& c : result) if (between(c, 'A', 'Z')) c = static_cast<char>(c - 'A' + 'a');
    return result;
}

bool name(std::string_view value)
{
    return !value.empty() && value.size() <= max_name_bytes &&
           (lower(value.front()) || digit(value.front())) &&
           std::all_of(value.begin(), value.end(), [](char c) {
               return lower(c) || digit(c) || c == '_' || c == '-';
           });
}

bool label(std::string_view value)
{
    return !value.empty() && value.size() <= 128 && value.front() != '.' && value.back() != '.' &&
           value.find("..") == std::string_view::npos &&
           std::all_of(value.begin(), value.end(), [](char c) {
               return alpha(c) || digit(c) || c == '_' || c == '-' || c == '.' || c == ':';
           });
}

bool version(std::string_view value)
{
    return !value.empty() && value.size() <= max_name_bytes && digit(value.front()) &&
           std::all_of(value.begin(), value.end(), [](char c) {
               return alpha(c) || digit(c) || c == '.' || c == '-' || c == '+';
           });
}

bool component(std::string_view part)
{
    if (part.empty() || part.front() == '.' || part.back() == '.' ||
        !std::all_of(part.begin(), part.end(), [](char c) {
            return alpha(c) || digit(c) || c == '.' || c == '_' || c == '-';
        })) return false;
    const auto stem = fold(part.substr(0, part.find('.')));
    return stem != "con" && stem != "prn" && stem != "aux" && stem != "nul" &&
           !(stem.size() == 4 && (stem.compare(0, 3, "com") == 0 || stem.compare(0, 3, "lpt") == 0) &&
             digit(stem[3]));
}

bool path_in(std::string_view path, std::initializer_list<std::string_view> allowed)
{
    if (path.size() > max_path_bytes) return false;
    auto slash = path.find('/');
    if (slash == std::string_view::npos ||
        std::find(allowed.begin(), allowed.end(), path.substr(0, slash)) == allowed.end()) return false;
    path.remove_prefix(slash + 1);
    while ((slash = path.find('/')) != std::string_view::npos) {
        if (!component(path.substr(0, slash))) return false;
        path.remove_prefix(slash + 1);
    }
    return component(path);
}

bool server_source(std::string_view path)
{
    return path_in(path, {"server", "shared"}) && fs::path(path).extension() == ".lua";
}

bool client_source(std::string_view path)
{
    return path_in(path, {"client", "shared"}) && fs::path(path).extension() == ".lua";
}

bool client_file(std::string_view path)
{
    if (!path_in(path, {"client", "shared", "ui", "assets"})) return false;
    constexpr std::string_view blocked[] = {
        ".app", ".bat", ".cmd", ".com", ".cpl", ".dll", ".dylib", ".efi", ".exe",
        ".msi", ".ocx", ".ps1", ".scr", ".sh", ".so", ".sys", ".vbs"
    };
    const auto filename = fold(path.substr(path.rfind('/') + 1));
    const auto extension = filename.rfind('.');
    if (extension == std::string_view::npos) return true;
    const auto suffix = std::string_view(filename).substr(extension);
    return std::find(std::begin(blocked), std::end(blocked), suffix) == std::end(blocked) &&
           filename.find(".so.") == std::string::npos;
}

class PortablePaths {
public:
    void add(const std::string& path)
    {
        std::size_t end{};
        do {
            end = path.find('/', end + 1);
            const auto prefix = path.substr(0, end);
            const bool file = end == std::string::npos;
            const auto result = entries_.emplace(fold(prefix), Entry{prefix, file});
            if (!result.second &&
                (result.first->second.path != prefix || result.first->second.file != file)) {
                invalid("client path collision: " + path);
            }
        } while (end != std::string::npos);
    }

private:
    struct Entry { std::string path; bool file; };
    std::map<std::string, Entry> entries_;
};

void unique(Names& values, const std::string& value, std::string_view field)
{
    if (!values.emplace(value).second) invalid("duplicate " + std::string(field) + ": " + value);
}

Json parse(std::string_view bytes)
{
    std::array<Names, max_json_depth + 2> keys;
    return Json::parse(bytes.begin(), bytes.end(), [&](int depth, Json::parse_event_t event, Json& item) {
        if (depth < 0 || static_cast<unsigned>(depth) > max_json_depth) invalid("JSON nesting limit exceeded");
        const auto level = static_cast<std::size_t>(depth);
        if (event == Json::parse_event_t::object_start) keys[level + 1].clear();
        if (event == Json::parse_event_t::key) unique(keys[level], item.get<std::string>(), "JSON member");
        return true;
    });
}

void object(const Json& value, std::initializer_list<std::string_view> fields)
{
    if (!value.is_object()) invalid("expected an object");
    for (const auto& item : value.items()) {
        if (std::find(fields.begin(), fields.end(), item.key()) == fields.end()) {
            invalid("unknown JSON member: " + item.key());
        }
    }
}

const Json& optional(const Json& value, const char* key)
{
    static const auto empty = Json::array();
    const auto found = value.find(key);
    return found == value.end() ? empty : *found;
}

std::string string(const Json& value, bool (*validate)(std::string_view), const char* field)
{
    const auto text = value.get<std::string>();
    if (!validate(text)) invalid("invalid " + std::string(field) + ": " + text.substr(0, max_name_bytes));
    return text;
}

std::vector<std::string> strings(const Json& value, bool (*validate)(std::string_view), const char* field,
                                 std::size_t limit)
{
    if (!value.is_array() || value.size() > limit) invalid("invalid list: " + std::string(field));
    std::vector<std::string> output;
    Names seen;
    for (const auto& item : value) {
        auto text = string(item, validate, field);
        unique(seen, fold(text), field);
        output.push_back(std::move(text));
    }
    return output;
}

std::uint32_t number(const Json& value, std::uint32_t limit, const char* field)
{
    if (!value.is_number_unsigned() || value.get<std::uint64_t>() > limit) {
        invalid("invalid number: " + std::string(field));
    }
    return value.get<std::uint32_t>();
}

void check_api(const Json& value)
{
    if (number(value, std::numeric_limits<std::uint32_t>::max(), "apiVersion") != api_version) {
        invalid("unsupported resource API version");
    }
}

std::vector<Dependency> dependencies(const Json& value)
{
    if (!value.is_array() || value.size() > max_resources) invalid("invalid dependencies list");
    std::vector<Dependency> output;
    Names seen;
    for (const auto& item : value) {
        object(item, {"name", "version"});
        auto id = string(item.at("name"), name, "dependency name");
        unique(seen, id, "dependency");
        output.push_back({std::move(id), string(item.at("version"), version, "dependency version")});
    }
    return output;
}

Json encode_dependencies(const std::vector<Dependency>& deps)
{
    auto result = Json::array();
    for (const auto& dep : deps) result.push_back({{"name", dep.name}, {"version", dep.version}});
    return result;
}

bool config_path(std::string_view path)
{
    return !path.empty() && path.size() <= 4096 && path.find('\0') == std::string_view::npos && valid_utf8(path);
}

struct Manifest {
    ServerResource server;
    std::vector<std::string> client_sources;
    std::vector<std::string> client_files;
    std::vector<std::string> client_caps;
};

Manifest read_manifest(const fs::path& root, const std::string& expected)
{
    const auto file = fs::path(expected) / "resource.json";
    try {
        const auto manifest = parse(io::read_file(root, file, max_document_bytes));
        object(manifest, {"name", "version", "apiVersion", "server", "client",
                          "dependencies", "permissions", "capabilities", "clientFiles"});
        check_api(manifest.at("apiVersion"));
        Manifest result;
        result.server.name = string(manifest.at("name"), name, "resource name");
        if (result.server.name != expected) invalid("resource name must match its directory: " + expected);
        result.server.version = string(manifest.at("version"), version, "resource version");
        result.server.dependencies = dependencies(optional(manifest, "dependencies"));
        result.server.permissions = strings(optional(manifest, "permissions"), label, "permissions", max_files);
        if (const auto caps = manifest.find("capabilities"); caps != manifest.end()) {
            object(*caps, {"server", "client"});
            result.server.capabilities = strings(optional(*caps, "server"), label, "server capabilities", max_files);
            result.client_caps = strings(optional(*caps, "client"), label, "client capabilities", max_files);
        }
        const auto entries = strings(optional(manifest, "server"), server_source, "server entry points", max_files);
        for (const auto& entry : entries) result.server.scripts.push_back({entry, {}});
        result.client_sources = strings(optional(manifest, "client"), client_source, "client entry points", max_files);
        result.client_files = strings(optional(manifest, "clientFiles"), client_file, "client files", max_files);
        return result;
    } catch (const std::exception& error) {
        io::fail(root / file, error.what());
    }
}

std::vector<Manifest> order_manifests(const Config& config)
{
    enum class Visit { visiting, done };
    struct Record { Visit visit; std::string version; };
    std::map<std::string, Record> visits;
    std::vector<Manifest> ordered;
    const auto visit = [&](auto& self, const std::string& id, const std::string& required) -> void {
        if (const auto found = visits.find(id); found != visits.end()) {
            if (found->second.visit == Visit::visiting) invalid("cyclic resource dependency at " + id);
            if (!required.empty() && required != found->second.version) invalid("resource version conflict at " + id);
            return;
        }
        if (visits.size() >= max_resources) invalid("resource count limit exceeded");
        const auto directory = config.root / id;
        if (!io::exists(directory, fs::file_type::directory)) io::fail(directory, "resource is missing");
        auto manifest = read_manifest(config.root, id);
        const auto& actual = manifest.server.version;
        if (!required.empty() && required != actual) invalid("resource version conflict at " + id);
        const auto record = visits.emplace(id, Record{Visit::visiting, actual}).first;
        for (const auto& dep : manifest.server.dependencies) self(self, dep.name, dep.version);
        record->second.visit = Visit::done;
        ordered.push_back(std::move(manifest));
    };
    Names selected;
    for (const auto& id : config.resources) {
        if (!name(id)) invalid("invalid active resource name");
        unique(selected, id, "active resource");
        visit(visit, id, {});
    }
    return ordered;
}

bool client_visible(const Manifest& resource)
{
    return !resource.client_sources.empty() || !resource.client_files.empty() || !resource.client_caps.empty();
}

Json encode_catalog(const Catalog& catalog)
{
    auto resources = Json::array();
    auto files = Json::array();
    for (const auto& file : catalog.files) {
        files.push_back({{"path", file.path}, {"sha256", file.sha256}, {"size", file.size}});
    }
    for (const auto& item : catalog.resources) {
        resources.push_back({{"name", item.name},
                             {"version", item.version},
                             {"dependencies", encode_dependencies(item.dependencies)},
                             {"capabilities", item.capabilities},
                             {"files", item.files},
                             {"entryPoints", item.entry_points}});
    }
    return Json{{"apiVersion", api_version}, {"resources", std::move(resources)}, {"files", std::move(files)}};
}

std::vector<std::uint32_t> indices(const Json& values, std::size_t count)
{
    if (!values.is_array() || values.size() > count) invalid("invalid catalog file indices");
    std::set<std::uint32_t> seen;
    std::vector<std::uint32_t> result;
    for (const auto& value : values) {
        if (count == 0) invalid("catalog file index is out of range");
        const auto index = number(value, static_cast<std::uint32_t>(count - 1), "file index");
        if (!seen.insert(index).second) invalid("duplicate catalog file index");
        result.push_back(index);
    }
    return result;
}

} // namespace

Config read_config(const fs::path& path)
{
    try {
        const auto value = parse(io::read_file(path, max_document_bytes));
        object(value, {"root", "resources", "serverAdapter"});
        const auto directory = fs::absolute(path).parent_path();
        Config result;
        result.root = (directory / fs::u8path(string(value.at("root"), config_path, "resource root"))).lexically_normal();
        result.resources = strings(value.at("resources"), name, "active resources", max_resources);
        if (const auto adapter = value.find("serverAdapter"); adapter != value.end()) {
            result.server_adapter = (directory / fs::u8path(string(*adapter, config_path, "server adapter"))).lexically_normal();
        }
        return result;
    } catch (const std::exception& error) {
        io::fail(path, error.what());
    }
}

Plan read_plan(const Config& config)
{
    if (!config.resources.empty() && !io::exists(config.root, fs::file_type::directory)) {
        io::fail(config.root, "resource root is missing");
    }
    auto manifests = order_manifests(config);
    Names client_names;
    for (const auto& manifest : manifests) if (client_visible(manifest)) client_names.insert(manifest.server.name);

    Plan result;
    std::size_t server_bytes = 0;
    std::size_t server_files = 0;
    std::size_t publication_bytes = 0;
    for (auto& manifest : manifests) {
        auto& server = manifest.server;
        for (auto& source : server.scripts) {
            if (++server_files > max_files) invalid("server script count limit exceeded");
            source.text = io::read_file(config.root, fs::path(server.name) / source.name, max_file_bytes);
            server_bytes += source.text.size();
            if (server_bytes > max_publication_bytes) invalid("server script size limit exceeded");
        }
        if (client_visible(manifest)) {
            ClientResource client;
            client.name = server.name;
            client.version = server.version;
            client.capabilities = std::move(manifest.client_caps);
            for (const auto& dep : server.dependencies) {
                if (client_names.count(dep.name)) client.dependencies.push_back(dep);
            }
            PortablePaths portable;
            std::map<std::string, std::uint32_t> seen;
            const auto append = [&](const std::string& path) -> std::uint32_t {
                portable.add(path);
                if (const auto existing = seen.find(path); existing != seen.end()) return existing->second;
                if (result.files.size() >= max_files) invalid("published file count limit exceeded");
                auto bytes = io::read_file(config.root, fs::path(server.name) / path, max_file_bytes, true);
                publication_bytes += bytes.size();
                if (publication_bytes > max_publication_bytes) invalid("publication size limit exceeded");
                const auto index = static_cast<std::uint32_t>(result.files.size());
                result.catalog.files.push_back({path, io::sha256(bytes), static_cast<std::uint32_t>(bytes.size())});
                result.files.push_back(std::move(bytes));
                client.files.push_back(index);
                seen.emplace(path, index);
                return index;
            };
            for (const auto& path : manifest.client_sources) client.entry_points.push_back(append(path));
            for (const auto& path : manifest.client_files) append(path);
            result.catalog.resources.push_back(std::move(client));
        }
        result.resources.push_back(std::move(server));
    }
    result.catalog_bytes = encode_catalog(result.catalog).dump();
    if (result.catalog_bytes.size() > max_catalog_bytes) invalid("catalog size limit exceeded");
    return result;
}

Catalog parse_catalog(std::string_view bytes)
{
    if (bytes.empty() || bytes.size() > max_catalog_bytes) invalid("invalid catalog size");
    const auto value = parse(bytes);
    object(value, {"apiVersion", "resources", "files"});
    check_api(value.at("apiVersion"));
    const auto& files = value.at("files");
    const auto& resources = value.at("resources");
    if (!files.is_array() || files.size() > max_files || !resources.is_array() || resources.size() > max_resources) {
        invalid("catalog entry limit exceeded");
    }

    Catalog result;
    std::map<std::string, std::uint32_t> sizes;
    std::size_t publication_bytes = 0;
    for (const auto& item : files) {
        object(item, {"path", "sha256", "size"});
        auto digest = string(item.at("sha256"), io::valid_digest, "SHA-256");
        const auto size = number(item.at("size"), max_file_bytes, "file size");
        const auto seen = sizes.emplace(digest, size);
        if (!seen.second && seen.first->second != size) invalid("conflicting sizes for the same SHA-256");
        result.files.push_back({string(item.at("path"), client_file, "published path"), std::move(digest), size});
        publication_bytes += size;
        if (publication_bytes > max_publication_bytes) invalid("publication size limit exceeded");
    }

    std::vector<bool> claimed(result.files.size());
    std::map<std::string, std::string> known;
    for (const auto& item : resources) {
        object(item, {"name", "version", "dependencies", "capabilities", "files", "entryPoints"});
        ClientResource resource;
        resource.name = string(item.at("name"), name, "resource name");
        resource.version = string(item.at("version"), version, "resource version");
        resource.dependencies = dependencies(item.at("dependencies"));
        resource.capabilities = strings(item.at("capabilities"), label, "client capabilities", max_files);
        resource.files = indices(item.at("files"), result.files.size());
        resource.entry_points = indices(item.at("entryPoints"), result.files.size());
        for (const auto& dep : resource.dependencies) {
            const auto found = known.find(dep.name);
            if (found == known.end() || found->second != dep.version) invalid("incompatible catalog dependency: " + dep.name);
        }
        if (!known.emplace(resource.name, resource.version).second) invalid("duplicate catalog resource: " + resource.name);

        Names paths;
        PortablePaths portable;
        for (auto index : resource.files) {
            if (claimed[index]) invalid("catalog file belongs to multiple resources");
            claimed[index] = true;
            const auto& path = result.files[index].path;
            portable.add(path);
            unique(paths, path, "catalog path");
        }
        for (auto index : resource.entry_points) {
            if (!client_source(result.files[index].path) ||
                std::find(resource.files.begin(), resource.files.end(), index) == resource.files.end()) {
                invalid("invalid client entry point");
            }
        }
        result.resources.push_back(std::move(resource));
    }
    if (std::find(claimed.begin(), claimed.end(), false) != claimed.end()) invalid("unassigned catalog file");
    return result;
}

} // namespace mp::resource
