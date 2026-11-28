#include <mp/adapter/adapter.h>
#include <mp/client/adapter_client.hpp>
#include <mp/shared/types/ipv4.hpp>

#include "platform/dynamic_library.hpp"

#include <algorithm>
#include <array>
#include <set>
#include <utility>

namespace mp {
namespace {

mp_adapter_state to_adapter(const EntityState& state)
{
    mp_adapter_state out{};
    std::copy(state.position.begin(), state.position.end(), out.position);
    std::copy(state.rotation.begin(), state.rotation.end(), out.rotation);
    std::copy(state.velocity.begin(), state.velocity.end(), out.velocity);
    out.animation = state.animation;
    return out;
}

EntityState from_adapter(const mp_adapter_state& state)
{
    EntityState out;
    std::copy_n(state.position, out.position.size(), out.position.begin());
    std::copy_n(state.rotation, out.rotation.size(), out.rotation.begin());
    std::copy_n(state.velocity, out.velocity.size(), out.velocity.begin());
    out.animation = state.animation;
    return out;
}

mp_adapter_entity to_adapter(const Entity& entity)
{
    const std::uint32_t kind = entity.kind == EntityKind::player ? MP_ADAPTER_PLAYER : MP_ADAPTER_OBJECT;
    return {entity.id, entity.world, kind,
            to_adapter(entity.state), entity.player.id, entity.player.nickname.data(),
            static_cast<std::uint32_t>(entity.player.nickname.size())};
}

bool valid_table(const mp_adapter_v1& api)
{
    if (api.size < sizeof(api)) return false;
    const auto caps = api.capabilities;
    if (!(caps & MP_ADAPTER_STATE) || (caps & ~(MP_ADAPTER_STATE | MP_ADAPTER_INPUT))) return false;
    if (!api.game_id || !*api.game_id || !api.version || !*api.version ||
        !api.supported_build_count || !api.supported_builds) return false;
    for (std::uint32_t i = 0; i < api.supported_build_count; ++i) {
        if (!api.supported_builds[i] || !*api.supported_builds[i]) return false;
    }
    return api.start && api.stop && api.tick && api.world_changed && api.spawned && api.updated &&
           api.despawned && api.disconnected && (!(caps & MP_ADAPTER_STATE) || api.read_state) &&
           (!(caps & MP_ADAPTER_INPUT) || (api.read_input && api.simulate_input && api.local_state));
}

}

struct AdapterClient::Impl {
    ClientCallbacks callbacks;
    PacketRegistry packets;
    ClientResourceOptions resource_options;
    std::unique_ptr<ClientSession> session;
    DynamicLibrary module;
    const mp_adapter_v1* api{};
    void* context{};
    std::set<EntityId> remote;
    std::deque<ChatMessage> chat_history;
    std::optional<std::uint32_t> chat_request;
    std::optional<ChatResult> chat_result;
    std::uint64_t chat_generation{};
    bool admitted{};
    bool closing{};
    std::string error;

    void unload()
    {
        module.reset();
        api = nullptr;
    }

    void clear_world()
    {
        for (const auto id : remote) api->despawned(context, id);
        remote.clear();
        if (std::exchange(admitted, false)) api->disconnected(context);
    }

    void reset_chat()
    {
        chat_history.clear();
        chat_request.reset();
        chat_result.reset();
        ++chat_generation;
    }

    void create_session()
    {
        auto client = callbacks;
        client.chat = [this](const ChatMessage& message) {
            constexpr std::size_t history_limit = 200;
            if (!closing) {
                chat_history.push_back(message);
                if (chat_history.size() > history_limit) chat_history.pop_front();
            }
            if (callbacks.chat) callbacks.chat(message);
        };
        client.chat_result = [this](const ChatResult& result) {
            if (chat_request == result.request) {
                chat_request.reset();
                chat_result = result;
            }
            if (callbacks.chat_result) callbacks.chat_result(result);
        };
        client.disconnected = [this] {
            closing = false;
            reset_chat();
            clear_world();
            if (callbacks.disconnected) callbacks.disconnected();
        };
        EntityCallbacks entities;
        entities.world_changed = [this](const Entity& entity) {
            admitted = true;
            const auto local = to_adapter(entity);
            api->world_changed(context, &local);
        };
        entities.spawned = [this](const Entity& entity) {
            remote.insert(entity.id);
            const auto copy = to_adapter(entity);
            api->spawned(context, &copy);
        };
        entities.updated = [this](EntityId id, const EntityState& state) {
            const auto copy = to_adapter(state);
            api->updated(context, id, &copy);
        };
        entities.despawned = [this](EntityId id) {
            remote.erase(id);
            api->despawned(context, id);
        };
        if (api->capabilities & MP_ADAPTER_INPUT) {
            entities.simulate_input = [this](const EntityState& previous, const InputCommand& input,
                                             std::chrono::milliseconds step, EntityState& next) {
                const auto from = to_adapter(previous);
                auto to = from;
                if (api->simulate_input(&from, input.bytes.data(), static_cast<std::uint32_t>(input.bytes.size()),
                                        static_cast<std::uint32_t>(step.count()), &to) != 1) return false;
                next = from_adapter(to);
                return true;
            };
            entities.local_state = [this](const EntityState& state, std::uint32_t processed) {
                const auto copy = to_adapter(state);
                api->local_state(context, &copy, processed);
            };
        }
        session = std::make_unique<ClientSession>(std::move(client), packets, std::move(entities));
        session->configure_resources(resource_options);
    }
};

AdapterClient::AdapterClient(ClientCallbacks callbacks, PacketRegistry packets)
    : impl_(std::make_unique<Impl>())
{
    impl_->callbacks = std::move(callbacks);
    impl_->packets = std::move(packets);
}

AdapterClient::~AdapterClient()
{
    // On an unhandled cleanup failure the loader reference must outlive detours.
    if (shutdown() != MP_OK) impl_->module.retain_until_process_exit();
}

bool AdapterClient::configure_log(const std::filesystem::path& path, bool trace_packets)
{
    return impl_->session && impl_->session->configure_log(path, trace_packets);
}

bool AdapterClient::configure_resources(ClientResourceOptions options)
{
    auto& host = *impl_;
    if (host.session && !host.session->configure_resources(options)) return false;
    host.resource_options = std::move(options);
    return true;
}

bool AdapterClient::resources_ready() const noexcept
{
    return impl_->session && impl_->session->resources_ready();
}

std::uint64_t AdapterClient::resource_bytes_received() const noexcept
{
    return impl_->session ? impl_->session->resource_bytes_received() : 0;
}

std::optional<std::string_view> AdapterClient::resource_file(std::string_view resource, std::string_view path) const
{
    return impl_->session ? impl_->session->resource_file(resource, path) : std::nullopt;
}

bool AdapterClient::dispatch_key(std::string_view key)
{
    return impl_->session && impl_->session->dispatch_key(key);
}

bool AdapterClient::notify_death(EntityId entity)
{
    return impl_->session && impl_->session->notify_death(entity);
}

mp_result AdapterClient::load(const std::filesystem::path& path)
{
    auto& host = *impl_;
    if (host.module) return MP_BUSY;
    host.error.clear();
    if (!path.is_absolute()) {
        host.error = "Adapter path must be absolute";
        return MP_INVALID_ARGUMENT;
    }
    if (!host.module.open(path, host.error)) return MP_RUNTIME_ERROR;
    const auto query = host.module.function<mp_adapter_query_fn>("mp_adapter_query");
    if (!query) {
        host.error = "Missing mp_adapter_query export";
        host.unload();
        return MP_RUNTIME_ERROR;
    }
    const auto queried = query(MP_ADAPTER_ABI_V1, &host.api);
    if (queried != MP_OK || !host.api || !valid_table(*host.api)) {
        host.error = "Incompatible adapter ABI or capabilities";
        host.unload();
        return queried != MP_OK ? queried : MP_INVALID_ARGUMENT;
    }
    const auto started = host.api->start(&host.context);
    if (started != MP_OK || !host.context) {
        host.error = "Adapter start failed";
        const auto cleanup = shutdown();
        return cleanup != MP_OK ? cleanup : started == MP_OK ? MP_RUNTIME_ERROR : started;
    }
    try {
        host.create_session();
    } catch (...) {
        const auto cleanup = shutdown();
        if (cleanup != MP_OK) return cleanup;
        host.error = "Cannot create adapter client session";
        return MP_RUNTIME_ERROR;
    }
    return MP_OK;
}

bool AdapterClient::connect(const std::string& address, std::uint16_t port, std::string nickname)
{
    if (!impl_->session) return false;
    if (!is_ipv4_address(address)) {
        impl_->error = "An explicit IPv4 address is required";
        return false;
    }
    impl_->error.clear();
    if (!impl_->session->connect(address, port, std::move(nickname))) return false;
    impl_->reset_chat();
    impl_->closing = false;
    return true;
}

void AdapterClient::tick(std::uint32_t elapsed_ms)
{
    auto& host = *impl_;
    if (!host.session) return;
    host.session->tick();
    host.api->tick(host.context, elapsed_ms);
    if (!host.admitted || host.closing) return;
    if (host.session->movement_mode() == MovementMode::input) {
        std::array<std::uint8_t, max_input_bytes> bytes{};
        std::uint32_t size{};
        if (host.api->read_input(host.context, bytes.data(), static_cast<std::uint32_t>(bytes.size()), &size) == 1 &&
            size <= bytes.size()) {
            host.session->send_input({{bytes.begin(), bytes.begin() + size}});
        }
    } else if (host.api->capabilities & MP_ADAPTER_STATE) {
        mp_adapter_state state{};
        if (host.api->read_state(host.context, &state) == 1) host.session->send_local_state(from_adapter(state));
    }
}

bool AdapterClient::chat_available() const noexcept
{
    return impl_->admitted && !impl_->closing;
}

bool AdapterClient::send_chat(std::string_view text)
{
    return chat_available() && impl_->session->send_chat(text);
}

bool AdapterClient::submit_chat(std::string_view text)
{
    auto& host = *impl_;
    if (!chat_available() || host.chat_request || host.chat_result) return false;
    host.chat_request = host.session->submit_chat(text);
    return host.chat_request.has_value();
}

std::optional<ChatResult> AdapterClient::take_chat_result() noexcept
{
    return std::exchange(impl_->chat_result, std::nullopt);
}

std::uint64_t AdapterClient::chat_generation() const noexcept { return impl_->chat_generation; }
const std::deque<ChatMessage>& AdapterClient::chat_history() const noexcept { return impl_->chat_history; }

void AdapterClient::disconnect()
{
    if (!impl_->session) return;
    impl_->closing = true;
    impl_->reset_chat();
    impl_->session->disconnect();
}

mp_result AdapterClient::shutdown()
{
    auto& host = *impl_;
    host.session.reset();
    host.clear_world();
    host.reset_chat();
    host.closing = false;
    if (host.context) {
        const auto result = host.api->stop(host.context);
        if (result != MP_OK) {
            host.error = "Adapter stop failed; module remains loaded";
            return result;
        }
        host.context = nullptr;
    }
    host.unload();
    return MP_OK;
}

const std::string& AdapterClient::diagnostic() const noexcept { return impl_->error; }

}
