#pragma once

#include <mp/server/server_session.hpp>

int run_dedicated(int argc, char** argv, std::unique_ptr<mp::ServerRules> rules = {},
                  mp::PacketRegistry packets = {}, mp::ServerSession** running_server = nullptr);
