#include <mp/client/client_session.hpp>
#include <mp/server/server_session.hpp>

int main()
{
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
    return client.player() ? 1 : 0;
}
