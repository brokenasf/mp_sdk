#include <mp/client/adapter_client.hpp>
#include <mp/server/server_session.hpp>

#include "../check.hpp"

#include <chrono>
#include <fstream>
#include <iomanip>
#include <thread>

namespace {

using namespace std::chrono_literals;
namespace fs = std::filesystem;

struct TemporaryDirectory {
    fs::path path = fs::temp_directory_path() /
        ("mp-installed-" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    TemporaryDirectory() { CHECK(fs::create_directory(path)); }
    ~TemporaryDirectory()
    {
        std::error_code ignored;
        fs::remove_all(path, ignored);
    }
};

void installed_resources(const char* client_module, const char* server_module,
                         const char* bad_module, const char* resources)
{
    TemporaryDirectory temporary;
    mp::ServerConfig config;
    config.bind = "127.0.0.1";
    config.port = 0;
    config.resource_config = temporary.path / "launch.json";
    config.log_file = temporary.path / "missing" / "server.log";
    const auto configure = [&](const char* adapter) {
        std::ofstream output(config.resource_config);
        output << "{\"root\":" << std::quoted(fs::absolute(fs::u8path(resources)).generic_u8string())
               << ",\"resources\":[\"demo\"],\"serverAdapter\":"
               << std::quoted(fs::absolute(fs::u8path(adapter)).generic_u8string()) << "}";
        CHECK(output.good());
    };

    configure(bad_module);
    {
        mp::ServerSession rejected(config);
        CHECK(!rejected.start());
        if (rejected.diagnostic().find("Incompatible server adapter ABI") == std::string::npos)
            std::cerr << rejected.diagnostic() << '\n';
        CHECK(rejected.diagnostic().find("Incompatible server adapter ABI") != std::string::npos);
    }
    configure(server_module);

    unsigned accepted{}, denied{};
    mp::ServerCallbacks policy;
    policy.allow_script_event = [&](const mp::PlayerInfo& player, std::string_view resource, std::string_view event) {
        if (resource != "demo" || event != "requestInfo") return true;
        if (player.nickname == "allowed") {
            ++accepted;
            return true;
        }
        ++denied;
        return false;
    };
    mp::ServerSession server(config, {}, {}, std::move(policy));
    CHECK(server.start());

    unsigned replies{}, forbidden_replies{}, errors{};
    bool native_called{}, denied_continued{}, sent_after_denial{};
    mp::ClientCallbacks allow;
    allow.chat = [&](const mp::ChatMessage& message) {
        if (message.text == "sandbox adapter") native_called = true;
        if (message.text == "server reply") ++replies;
        if (message.text == "session continues" && message.sender.nickname == "denied") denied_continued = true;
    };
    allow.error = [](mp::Error) { CHECK(false); };
    mp::AdapterClient adapter(std::move(allow));
    CHECK(adapter.load(fs::u8path(client_module)) == MP_OK);
    CHECK(adapter.configure_log(temporary.path / "missing" / "client.log"));

    mp::ClientCallbacks deny;
    deny.chat = [&](const mp::ChatMessage& message) {
        if (message.text == "F2 received" || message.text == "server reply") ++forbidden_replies;
    };
    deny.error = [&](mp::Error error) { CHECK(error == mp::Error::denied); ++errors; };
    mp::ClientSession other(std::move(deny));
    CHECK(other.configure_log(temporary.path / "missing" / "other.log"));

    mp::ClientResourceOptions options;
    options.capabilities = {"keys"};
    options.cache_root = temporary.path / "adapter-cache";
    CHECK(adapter.configure_resources(options));
    options.cache_root = temporary.path / "other-cache";
    CHECK(other.configure_resources(std::move(options)));
    CHECK(adapter.connect("127.0.0.1", server.port(), "allowed"));
    CHECK(other.connect("127.0.0.1", server.port(), "denied"));

    bool pressed{};
    const auto deadline = std::chrono::steady_clock::now() + 10s;
    while (std::chrono::steady_clock::now() < deadline) {
        server.tick();
        adapter.tick(2);
        other.tick();
        if (!pressed && adapter.resources_ready() && other.resources_ready()) {
            CHECK(adapter.dispatch_key("F2"));
            CHECK(other.dispatch_key("F2"));
            pressed = true;
        }
        if (errors && !sent_after_denial) sent_after_denial = other.send_chat("session continues");
        if (replies && denied_continued) break;
        std::this_thread::sleep_for(2ms);
    }
    CHECK(pressed && native_called && replies == 1);
    CHECK(accepted == 1 && denied == 1 && errors == 1 && forbidden_replies == 0 && denied_continued);
    CHECK(adapter.shutdown() == MP_OK);
    server.stop();
}

}

int main(int argc, char** argv)
{
    mp::AdapterClient adapter;
    if (argc != 5 || adapter.load(std::filesystem::path(argv[1])) != MP_OK ||
        adapter.shutdown() != MP_OK) return 1;
    mp::ClientSession client({}, {}, mp::EntityCallbacks{});
    mp::ServerConfig config;
    config.bind = "127.0.0.1";
    config.port = 0;
    mp::ServerSession server(config, {}, {}, mp::ServerCallbacks{});
    if (!server.start() || !server.port()) return 1;
    const auto object = server.create_object(0);
    if (!object || !server.entity(object) || !server.update_object(object, {}) ||
        !server.destroy_object(object) || server.entity(object)) return 1;
    server.stop();
    config.movement_mode = mp::MovementMode::input;
    config.simulate_input = [](const mp::EntityState&, const mp::InputCommand&,
                               std::chrono::milliseconds, mp::EntityState&) { return true; };
    mp::ServerSession input_server(config);
    if (!input_server.start() || client.send_input({{1}})) return 1;
    input_server.stop();
    installed_resources(argv[1], argv[2], argv[3], argv[4]);
    return client.player() ? 1 : 0;
}
