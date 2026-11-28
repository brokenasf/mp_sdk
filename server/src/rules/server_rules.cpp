#include <mp/server/server_rules.hpp>

namespace mp {

bool ServerRules::allow_join(std::string_view) { return true; }
bool ServerRules::allow_movement(const PlayerInfo&, const PlayerState*, const PlayerState&,
                                 std::chrono::milliseconds) { return true; }
bool ServerRules::allow_chat(const PlayerInfo&, std::string_view) { return true; }

}
