#include <winsock2.h>
#include <ws2tcpip.h>

#include "platform/arizona_servers.hpp"

#include <algorithm>
#include <array>
#include <chrono>
#include <cstring>
#include <nlohmann/json.hpp>

namespace {
	bool valid_host(const std::string& host)
	{
		return !host.empty() && host.size() <= 253 &&
			host.find_first_not_of("ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789.-") == std::string::npos;
	}

	std::optional<unsigned> read_number(const nlohmann::json& item, const char* key, unsigned max)
	{
		const auto value = item.find(key);
		if (value == item.end() || !value->is_number_unsigned() || *value > max)
			return std::nullopt;
		return value->get<unsigned>();
	}

	struct winsock_session {
		~winsock_session() { WSACleanup(); }
	};

	struct udp_socket {
		SOCKET value;
		~udp_socket() { closesocket(value); }
	};
}

std::vector<arizona::server_t> arizona::parse_catalog(const std::string& response)
{
	const auto json = nlohmann::json::parse(response, nullptr, false);
	if (!json.is_object())
		return {};
	std::vector<server_t> servers;
	for (const char* group : { "arizona", "vc" }) {
		const auto items = json.find(group);
		if (items == json.end() || !items->is_array())
			continue;
		std::vector<std::pair<unsigned, server_t>> group_servers;
		for (const auto& item : *items) {
			if (!item.is_object())
				continue;
			const auto name = item.find("name");
			const auto host = item.find("ip");
			const auto locked = item.find("password");
			const auto number = read_number(item, "number", 65535);
			const auto port = read_number(item, "port", 65535);
			const auto online = read_number(item, "online", 65535);
			const auto capacity = read_number(item, "maxplayers", 65535);
			if (name == item.end() || !name->is_string() || host == item.end() || !host->is_string()
				|| !number || !port || *port == 0 || !online || !capacity)
				continue;
			const auto hostname = host->get<std::string>();
			const auto title = name->get<std::string>();
			if (!valid_host(hostname) || title.empty() || title.size() > 160)
				continue;
			// Unknown protection state is treated as requiring the official client.
			const bool password = locked == item.end() || !locked->is_boolean() || locked->get<bool>();
			const auto id = hostname + ":" + std::to_string(*port);
			group_servers.emplace_back(*number, server_t{ id, title, hostname, *port, *online, *capacity, password });
		}
		std::stable_sort(group_servers.begin(), group_servers.end(), [](const auto& a, const auto& b) {
			return a.first < b.first;
		});
		for (auto& entry : group_servers) {
			if (std::none_of(servers.begin(), servers.end(), [&](const server_t& value) { return value.id == entry.second.id; }))
				servers.push_back(std::move(entry.second));
		}
	}
	return servers;
}

std::optional<unsigned> arizona::ping(const server_t& server)
{
	WSADATA data{};
	if (WSAStartup(MAKEWORD(2, 2), &data) != 0)
		return std::nullopt;
	const winsock_session session;

	addrinfo hints{};
	hints.ai_family = AF_INET;
	hints.ai_socktype = SOCK_DGRAM;
	hints.ai_protocol = IPPROTO_UDP;
	hints.ai_flags = AI_NUMERICSERV;
	addrinfo* addresses = nullptr;
	if (getaddrinfo(server.host.c_str(), std::to_string(server.port).c_str(), &hints, &addresses) != 0)
		return std::nullopt;
	sockaddr_in address{};
	std::memcpy(&address, addresses->ai_addr, sizeof(address));
	freeaddrinfo(addresses);

	const auto socket_handle = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
	if (socket_handle == INVALID_SOCKET)
		return std::nullopt;
	const udp_socket socket{ socket_handle };
	const DWORD timeout_ms = 1200;
	if (setsockopt(socket.value, SOL_SOCKET, SO_RCVTIMEO, reinterpret_cast<const char*>(&timeout_ms), sizeof(timeout_ms)) != 0
		|| connect(socket.value, reinterpret_cast<const sockaddr*>(&address), sizeof(address)) != 0)
		return std::nullopt;

	std::array<char, 15> packet{ 'S', 'A', 'M', 'P' };
	std::memcpy(packet.data() + 4, &address.sin_addr, sizeof(address.sin_addr));
	packet[8] = static_cast<char>(server.port & 0xff);
	packet[9] = static_cast<char>(server.port >> 8);
	packet[10] = 'p';
	const auto nonce = GetTickCount();
	std::memcpy(packet.data() + 11, &nonce, sizeof(nonce));
	const auto start = std::chrono::steady_clock::now();
	if (send(socket.value, packet.data(), static_cast<int>(packet.size()), 0) != static_cast<int>(packet.size()))
		return std::nullopt;
	std::array<char, 16> response{};
	if (recv(socket.value, response.data(), static_cast<int>(response.size()), 0) != static_cast<int>(packet.size())
		|| !std::equal(packet.begin(), packet.end(), response.begin()))
		return std::nullopt;
	const auto elapsed = std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - start);
	return static_cast<unsigned>(elapsed.count());
}
