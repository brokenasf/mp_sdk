#include <mp/client/client_session.hpp>
#include <mp/server/server_session.hpp>

int main()
{
    mp::ClientSession client;
    mp::ServerConfig config;
    config.bind = "127.0.0.1";
    config.port = 0;
    mp::ServerSession server(config, {}, {}, mp::ServerCallbacks{});
    if (!server.start() || !server.port()) return 1;
    server.stop();
    return client.player() ? 1 : 0;
}
