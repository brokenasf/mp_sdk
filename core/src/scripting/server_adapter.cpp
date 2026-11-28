#include "server_adapter.hpp"

#include "platform/dynamic_library.hpp"
#include "protocol/utf8.hpp"
#include <mp/adapter/server_adapter.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <set>
#include <type_traits>

namespace mp::script {
namespace {

bool name_part(mp_lua_text text)
{
    if (!text.data || !text.size || text.size > 30) return false;
    const auto alpha = [](char c) { return c >= 'a' && c <= 'z'; };
    return alpha(text.data[0]) && std::all_of(text.data + 1, text.data + text.size, [&](char c) {
        return alpha(c) || (c >= '0' && c <= '9') || c == '_';
    });
}

mp_lua_value argument(const Value& value)
{
    mp_lua_value result{};
    std::visit([&](const auto& item) {
        using T = std::decay_t<decltype(item)>;
        if constexpr (std::is_same_v<T, bool>) {
            result.type = MP_LUA_BOOLEAN;
            result.as.boolean = item;
        } else if constexpr (std::is_same_v<T, std::int64_t>) {
            result.type = MP_LUA_INTEGER;
            result.as.integer = item;
        } else if constexpr (std::is_same_v<T, double>) {
            result.type = MP_LUA_NUMBER;
            result.as.number = item;
        } else if constexpr (std::is_same_v<T, std::string>) {
            result.type = MP_LUA_STRING;
            result.as.string = {item.data(), static_cast<std::uint32_t>(item.size())};
        }
    }, value);
    return result;
}

struct Results {
    Values values;
    bool called{};
    bool accepted{};
};

mp_result MP_CALL write_results(void* opaque, const mp_lua_value* values, std::uint32_t count)
{
    auto& result = *static_cast<Results*>(opaque);
    if (result.called) {
        result.accepted = false;
        return MP_INVALID_ARGUMENT;
    }
    result.called = true;
    if (count > MP_LUA_MAX_VALUES || (count && !values)) return MP_INVALID_ARGUMENT;
    try {
        for (std::uint32_t i = 0; i < count; ++i) {
            const auto& item = values[i];
            switch (item.type) {
            case MP_LUA_NIL:
                result.values.emplace_back(std::monostate{});
                break;
            case MP_LUA_BOOLEAN:
                if (item.as.boolean > 1) return MP_INVALID_ARGUMENT;
                result.values.emplace_back(item.as.boolean != 0);
                break;
            case MP_LUA_INTEGER:
                result.values.emplace_back(item.as.integer);
                break;
            case MP_LUA_NUMBER:
                if (!std::isfinite(item.as.number)) return MP_INVALID_ARGUMENT;
                result.values.emplace_back(item.as.number);
                break;
            case MP_LUA_STRING: {
                const auto& text = item.as.string;
                if (text.size > MP_LUA_MAX_STRING_BYTES || (text.size && !text.data)) return MP_INVALID_ARGUMENT;
                const std::string_view view(text.data ? text.data : "", text.size);
                if (!valid_utf8(view)) return MP_INVALID_ARGUMENT;
                result.values.emplace_back(std::string(view));
                break;
            }
            default:
                return MP_INVALID_ARGUMENT;
            }
        }
    } catch (...) {
        return MP_OUT_OF_MEMORY;
    }
    result.accepted = true;
    return MP_OK;
}

}

struct ServerAdapter::Impl {
    DynamicLibrary module;
    const mp_server_adapter_v1* api{};
    void* context{};
    bool started{};
    std::string id;
    std::set<std::string, std::less<>> capabilities;
    std::vector<AdapterFunction> bindings;
    bool registration_failed{};

    ~Impl()
    {
        bindings.clear();
        if (started || context) api->stop(context);
    }

    static mp_result MP_CALL add_function(void* opaque, mp_lua_text text, mp_lua_function_fn call)
    {
        auto& self = *static_cast<Impl*>(opaque);
        try {
            constexpr std::size_t max_functions = 128;
            if (name_part(text) && call && self.bindings.size() < max_functions) {
                auto name = self.id + "." + std::string(text.data, text.size);
                const auto exists = [&](const AdapterFunction& binding) { return binding.name == name; };
                if (std::none_of(self.bindings.begin(), self.bindings.end(), exists)) {
                    self.bindings.push_back({name, "adapter." + name,
                        [&self, call](const Values& input, Values& output, std::string& error) {
                            return self.invoke(call, input, output, error);
                        }});
                    return MP_OK;
                }
            }
        } catch (...) {
            self.registration_failed = true;
            return MP_OUT_OF_MEMORY;
        }
        self.registration_failed = true;
        return MP_INVALID_ARGUMENT;
    }

    static mp_result MP_CALL add_capability(void* opaque, mp_lua_text text)
    {
        auto& self = *static_cast<Impl*>(opaque);
        try {
            constexpr std::size_t max_capabilities = 64;
            if (name_part(text) && self.capabilities.size() < max_capabilities &&
                self.capabilities.emplace(text.data, text.size).second) return MP_OK;
        } catch (...) {
            self.registration_failed = true;
            return MP_OUT_OF_MEMORY;
        }
        self.registration_failed = true;
        return MP_INVALID_ARGUMENT;
    }

    bool invoke(mp_lua_function_fn call, const Values& input, Values& output, std::string& error)
    {
        if (input.size() > MP_LUA_MAX_VALUES) {
            error = "Too many server adapter arguments";
            return false;
        }
        std::array<mp_lua_value, MP_LUA_MAX_VALUES> args{};
        for (std::size_t i = 0; i < input.size(); ++i) {
            if (const auto* text = std::get_if<std::string>(&input[i]);
                text && (text->size() > MP_LUA_MAX_STRING_BYTES || !valid_utf8(*text))) {
                error = "Invalid server adapter string argument";
                return false;
            }
            if (const auto* number = std::get_if<double>(&input[i]); number && !std::isfinite(*number)) {
                error = "Invalid server adapter number argument";
                return false;
            }
            args[i] = argument(input[i]);
        }
        Results result;
        const auto code = call(context, args.data(), static_cast<std::uint32_t>(input.size()), &result, write_results);
        if (code != MP_OK || (result.called && !result.accepted)) {
            error = code == MP_OK ? "Invalid server adapter result"
                                  : "Server adapter function returned " + std::to_string(code);
            return false;
        }
        output = std::move(result.values);
        return true;
    }
};

ServerAdapter::ServerAdapter() = default;
ServerAdapter::~ServerAdapter() = default;

bool ServerAdapter::load(const std::filesystem::path& path, std::string& error)
{
    if (impl_ || !path.is_absolute()) {
        error = "Server adapter requires an absolute path and an empty loader";
        return false;
    }
    auto next = std::make_unique<Impl>();
    if (!next->module.open(path, error)) return false;
    const auto query = next->module.function<mp_server_adapter_query_fn>("mp_server_adapter_query");
    if (!query || query(MP_SERVER_ADAPTER_ABI_V1, &next->api) != MP_OK ||
        !next->api || next->api->size < sizeof(mp_server_adapter_v1) ||
        !name_part(next->api->id) || !next->api->start || !next->api->stop) {
        error = "Incompatible server adapter ABI";
        return false;
    }
    next->id.assign(next->api->id.data, next->api->id.size);
    next->capabilities.insert("adapter." + next->id);
    const mp_server_adapter_host_v1 registrar{sizeof(registrar), next.get(),
                                               Impl::add_function, Impl::add_capability};
    const auto result = next->api->start(&registrar, &next->context);
    next->started = result == MP_OK;
    if (!next->started || next->registration_failed) {
        error = "Server adapter startup or registration failed (" + std::to_string(result) + ")";
        return false;
    }
    impl_ = std::move(next);
    return true;
}

void ServerAdapter::reset() noexcept { impl_.reset(); }

const std::vector<AdapterFunction>& ServerAdapter::functions() const noexcept
{
    static const std::vector<AdapterFunction> empty;
    return impl_ ? impl_->bindings : empty;
}

bool ServerAdapter::supports(std::string_view capability) const
{
    return impl_ && impl_->capabilities.find(capability) != impl_->capabilities.end();
}

}
