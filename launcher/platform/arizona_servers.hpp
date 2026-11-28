#pragma once

#include <optional>
#include <string>
#include <vector>

namespace arizona {
	struct server_t {
		std::string id;
		std::string name;
		std::string host;
		unsigned port;
		unsigned online;
		unsigned capacity;
		bool password;
	};

	std::vector<server_t> parse_catalog(const std::string& response);
	std::optional<unsigned> ping(const server_t& server);
}
