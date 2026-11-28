#include <mp/client/adapter_client.hpp>
#include <mp/server/server_session.hpp>

int main(int argc, char** argv)
{
    mp::AdapterClient adapter;
    if (argc != 2 || adapter.load(std::filesystem::path(argv[1])) != MP_OK ||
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
    return client.player() ? 1 : 0;
}
