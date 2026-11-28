#include "client_resources.hpp"

#include "platform/windows/diagnostics/log.hpp"
#include "protocol/message_codec.hpp"
#include "protocol/messages/resource.hpp"

#include <algorithm>
#include <stdexcept>
#include <utility>

namespace mp {
namespace {

constexpr auto transfer_timeout = std::chrono::seconds(30);

template <typename T>
bool finished(const std::future<T>& future)
{
    return future.valid() && future.wait_for(std::chrono::seconds::zero()) == std::future_status::ready;
}

}

ClientResources::ClientResources(ClientResourceOptions options, script::Services services, Log& log,
                                 const bool& trace_packets, Send send)
    : options_(std::move(options)), log_(log), trace_packets_(trace_packets),
      services_(std::move(services)), send_(std::move(send))
{
    services_.capability = [this](std::string_view name) { return capability(name); };
    services_.log = [this](std::string_view message) {
        log_.write("lua", message);
        if (options_.diagnostic) options_.diagnostic(message);
    };
    services_.trace = [this](std::string_view resource, std::string_view operation) {
        log_.write("lua.call", resource, operation);
    };
    services_.read_file = [this](std::string_view name, std::string_view path) { return file(name, path); };
    services_.emit_remote = [this](std::string_view resource, std::string_view name, PlayerId target,
                                   const script::Values& values) {
        return (ready_ || initial_events_) && !target &&
               send_(pack(wire::ScriptEvent{generation_, std::string(resource), std::string(name), values})) ==
                   EnetTransport::Send::sent;
    };
}

ClientResources::~ClientResources()
{
    reset();
}

bool ClientResources::begin(std::string_view address, std::uint16_t port)
{
    try {
        cache_.emplace(options_.cache_root, address, port);
        canceled_ = std::make_shared<std::atomic_bool>(false);
        bytes_received_ = 0;
        return true;
    } catch (const std::exception& error) {
        diagnostic(error.what());
        return false;
    }
}

void ClientResources::negotiated(bool supported, Clock::time_point now)
{
    supported_ = supported && cache_.has_value();
    if (supported_) deadline_ = now + transfer_timeout;
}

void ClientResources::reset()
{
    if (canceled_) canceled_->store(true, std::memory_order_relaxed);
    scripts_.reset();
    canceled_.reset();
    cache_.reset();
    preparing_ = {};
    storing_ = {};
    publication_.reset();
    catalog_bytes_.clear();
    receiving_.clear();
    next_file_ = 0;
    generation_ = 0;
    world_publication_ = 0;
    catalog_size_ = 0;
    deadline_ = {};
    requested_ = false;
    supported_ = false;
    activated_ = false;
    ready_submitted_ = false;
    initial_events_.reset();
    ready_ = false;
}

bool ClientResources::capability(std::string_view name) const
{
    return std::find(options_.capabilities.begin(), options_.capabilities.end(), name) != options_.capabilities.end();
}

void ClientResources::diagnostic(std::string_view message) const
{
    log_.write("client", message);
    if (options_.diagnostic) options_.diagnostic(message);
}

bool ClientResources::receive_catalog(PacketReader& reader, Clock::time_point now)
{
    wire::ResourceCatalogChunk chunk;
    if (!wire::unpack(reader, chunk) || preparing_.valid() || publication_ ||
        chunk.offset != catalog_bytes_.size() ||
        (world_publication_ && world_publication_ != chunk.generation)) return false;
    if (!generation_) {
        generation_ = chunk.generation;
        catalog_size_ = chunk.total_size;
        catalog_bytes_.reserve(catalog_size_);
    }
    if (chunk.generation != generation_ || chunk.total_size != catalog_size_) return false;
    catalog_bytes_.append(chunk.bytes);
    deadline_ = now + transfer_timeout;
    if (catalog_bytes_.size() < catalog_size_) return true;

    if (!worker_) worker_ = std::make_unique<resource::Worker>();
    preparing_ = worker_->submit([bytes = std::exchange(catalog_bytes_, {}), cache = *cache_, canceled = canceled_] {
        Prepared result;
        result.catalog = resource::parse_catalog(bytes);
        result.bytes.reserve(result.catalog.files.size());
        for (const auto& file : result.catalog.files) {
            if (canceled->load(std::memory_order_relaxed)) break;
            result.bytes.push_back(cache.read(file));
        }
        return result;
    });
    return preparing_.valid();
}

bool ClientResources::receive_file(PacketReader& reader, Clock::time_point now)
{
    wire::ResourceFileChunk chunk;
    if (!publication_ || !requested_ || !wire::unpack(reader, chunk) ||
        chunk.generation != generation_ || chunk.index != next_file_ ||
        chunk.offset != receiving_.size()) return false;
    const auto& file = publication_->catalog.files[next_file_];
    if (chunk.bytes.size() > file.size - receiving_.size() || (chunk.bytes.empty() && file.size)) return false;
    bytes_received_ += chunk.bytes.size();
    receiving_.append(chunk.bytes);
    deadline_ = now + transfer_timeout;
    if (receiving_.size() != file.size) return true;

    requested_ = false;
    storing_ = worker_->submit([bytes = std::exchange(receiving_, {}), file, cache = *cache_, canceled = canceled_]() mutable {
        if (!canceled->load(std::memory_order_relaxed)) cache.store(file, bytes);
        return std::move(bytes);
    });
    return storing_.valid();
}

bool ClientResources::receive(wire::Kind kind, PacketReader& reader, Clock::time_point now)
{
    if (!supported_) return false;
    try {
        switch (kind) {
        case wire::Kind::resource_catalog_chunk: return receive_catalog(reader, now);
        case wire::Kind::resource_file_chunk: return receive_file(reader, now);
        case wire::Kind::resource_ready: return receive_ready(reader);
        case wire::Kind::script_event: {
            if (scripts_ && scripts_->failure()) return true;
            wire::ScriptEvent event;
            if ((!ready_ && !initial_events_) || !wire::unpack(reader, event) ||
                event.generation != generation_) return false;
            scripts_->remote(event.resource, event.name, 0, std::move(event.arguments));
            return true;
        }
        default: return false;
        }
    } catch (const std::exception& error) {
        diagnostic(error.what());
        return false;
    }
}

bool ClientResources::receive_initial_world(PacketReader& reader, std::uint32_t world_generation)
{
    wire::ResourceInitialWorld world;
    if (!supported_ || world_publication_ || !wire::unpack(reader, world) ||
        world.world_generation != world_generation || (generation_ && generation_ != world.generation)) return false;
    world_publication_ = world.generation;
    return true;
}

bool ClientResources::receive_ready(PacketReader& reader)
{
    wire::ResourceReady acknowledgement;
    if (ready_ || initial_events_ || !ready_submitted_ || !wire::unpack(reader, acknowledgement) ||
        acknowledgement.generation != generation_) return false;
    const auto local = services_.entity(services_.player_entity(services_.local_player()));
    if (!local) return false;
    scripts_->emit("worldChanged", &*local);
    for (const auto& entity : services_.list_entities(local->world)) scripts_->emit("entityCreated", &entity);
    scripts_->emit("playerReady", &*local);
    initial_events_ = scripts_->event_fence();
    return true;
}

bool ClientResources::activate()
{
    scripts_ = std::make_unique<script::ScriptHost>(false, services_);
    for (const auto& entry : publication_->catalog.resources) {
        if (entry.entry_points.empty()) continue;
        std::vector<script::ScriptSource> sources;
        sources.reserve(entry.entry_points.size());
        for (const auto index : entry.entry_points)
            sources.push_back({publication_->catalog.files[index].path, *publication_->bytes[index]});
        if (!scripts_->start(entry.name, sources, {})) {
            diagnostic("Cannot start client Lua resource " + entry.name);
            scripts_.reset();
            return false;
        }
    }
    return true;
}

std::optional<Error> ClientResources::tick(const Entity* local, Clock::time_point now)
{
    if (!supported_) return {};
    if ((ready_ || initial_events_) && !scripts_->failure()) scripts_->tick(now);
    if (scripts_) {
        if (const auto failed = scripts_->failure()) {
            diagnostic("Client Lua resource stopped: " + std::string(*failed));
            return Error::denied;
        }
    }
    if (ready_) return {};
    if (now >= deadline_) {
        diagnostic("Resource transfer or startup timed out");
        return Error::timeout;
    }
    if (initial_events_) {
        if (!scripts_->events_pending(*initial_events_)) {
            initial_events_.reset();
            ready_ = true;
            log_.write("client", "Resources ready");
            if (options_.ready) options_.ready();
        }
        return {};
    }

    try {
        if (finished(preparing_)) {
            publication_ = preparing_.get();
            deadline_ = now + transfer_timeout;
            for (const auto& entry : publication_->catalog.resources) {
                for (const auto& requirement : entry.capabilities) {
                    if (capability(requirement)) continue;
                    diagnostic("Client resource " + entry.name + " requires " + requirement);
                    return Error::denied;
                }
            }
        }
        if (!publication_) return {};
        if (finished(storing_)) {
            publication_->bytes[next_file_] = storing_.get();
            const auto& files = publication_->catalog.files;
            for (std::size_t i = next_file_ + 1; i < files.size(); ++i) {
                if (!publication_->bytes[i] && files[i].sha256 == files[next_file_].sha256 &&
                    files[i].size == files[next_file_].size) {
                    publication_->bytes[i] = publication_->bytes[next_file_];
                }
            }
            ++next_file_;
            deadline_ = now + transfer_timeout;
        }
        if (storing_.valid() || requested_) return {};

        while (next_file_ < publication_->bytes.size() && publication_->bytes[next_file_]) ++next_file_;
        if (next_file_ < publication_->bytes.size()) {
            const auto result = send_(pack(wire::ResourceFileRequest{generation_,
                                            static_cast<std::uint32_t>(next_file_)}));
            if (result == EnetTransport::Send::failed) return Error::transport;
            requested_ = result == EnetTransport::Send::sent;
            return {};
        }
        if (!local || !world_publication_ || ready_submitted_) return {};
        if (!activated_) {
            if (!activate()) return Error::denied;
            activated_ = true;
        }
        const auto result = send_(pack(wire::ResourceReady{generation_}));
        if (result == EnetTransport::Send::failed) return Error::transport;
        if (result == EnetTransport::Send::queue_full) return {};

        ready_submitted_ = true;
        deadline_ = now + transfer_timeout;
        return {};
    } catch (const std::exception& error) {
        diagnostic(error.what());
        return Error::invalid_packet;
    }
}

void ClientResources::emit(std::string_view event, const Entity& entity)
{
    if (ready_ || initial_events_) scripts_->emit(event, &entity);
}

bool ClientResources::key(std::string_view name)
{
    if (!ready_ || !wire::valid_script_name(name)) return false;
    scripts_->key(name);
    return true;
}

bool ClientResources::death(const Entity& entity)
{
    if (!ready_ || !capability("death")) return false;
    emit("death", entity);
    return true;
}

std::optional<std::string_view> ClientResources::file(std::string_view resource, std::string_view path) const
{
    if (!publication_) return {};
    const auto& catalog = publication_->catalog;
    const auto owner = std::find_if(catalog.resources.begin(), catalog.resources.end(),
                                    [resource](const auto& item) { return item.name == resource; });
    if (owner == catalog.resources.end()) return {};
    for (const auto index : owner->files) {
        if (catalog.files[index].path == path && publication_->bytes[index])
            return std::string_view(*publication_->bytes[index]);
    }
    return {};
}

}
