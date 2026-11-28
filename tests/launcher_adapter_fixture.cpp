#include <mp/adapter/adapter.h>
#include <mp/adapter/windows_launch.hpp>

#include <cstdlib>

extern "C" MP_ADAPTER_EXPORT bool MP_CALL mp_launcher_fixture_check()
{
    const auto* expected_port = std::getenv("MP_EXPECTED_PORT");
    const auto* expected_nickname = std::getenv("MP_EXPECTED_NICKNAME");
    const auto connection = mp::read_adapter_connection();
    return connection && expected_port && expected_nickname && connection->address == "127.0.0.1" &&
           std::to_string(connection->port) == expected_port && connection->nickname == expected_nickname;
}
