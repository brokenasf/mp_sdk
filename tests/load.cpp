#include <mp/client/client_session.hpp>
#include <mp/shared/console/command_line_usage.hpp>
#include <mp/shared/types/limits.hpp>

#include <algorithm>
#include <charconv>
#include <iostream>
#include <set>
#include <thread>

namespace {

using namespace std::chrono_literals;
using Clock = std::chrono::steady_clock;

enum class Scenario { sparse, dense, churn, reconnect, mixed };

struct Config {
    std::string address;
    std::uint16_t port{};
    unsigned clients{}, seconds{}, workers = 4;
    Scenario scenario{};
};

struct Results {
    std::size_t ready{}, active{}, connects{}, reconnects{}, unexpected_disconnects{}, failures{};
    std::size_t snapshots{}, chat{}, max_visible{};
};

struct VirtualPlayer {
    VirtualPlayer(unsigned index, Results& results)
        : index(index), nickname("load-" + std::to_string(index)), results(results), client(callbacks()) {}

    mp::ClientCallbacks callbacks()
    {
        mp::ClientCallbacks result;
        result.connected = [&](const mp::SessionInfo& info) {
            if (prior_id && prior_id == info.player) ++results.failures;
            if (prior_id) ++results.reconnects;
            prior_id = info.player;
            ++results.connects;
        };
        result.spawned = [&](const mp::PlayerInfo& info) {
            if (!visible.insert(info.id).second || visible.size() > mp::max_visible_players) ++results.failures;
            results.max_visible = std::max(results.max_visible, visible.size());
        };
        result.despawned = [&](mp::PlayerId id) {
            if (!visible.erase(id)) ++results.failures;
        };
        result.remote_state = [&](mp::PlayerId id, const mp::PlayerState&) {
            if (!visible.count(id)) ++results.failures;
            if (measuring) ++results.snapshots;
        };
        result.chat = [&](const mp::ChatMessage&) {
            if (measuring) ++results.chat;
        };
        result.error = [&](mp::Error error) {
            if (error != mp::Error::rate_limited) {
                std::cerr << nickname << ": " << mp::error_message(error) << '\n';
                ++results.failures;
            }
        };
        result.disconnected = [&] {
            if (!expected_disconnect) ++results.unexpected_disconnects;
            if (!visible.empty()) ++results.failures;
            stopped = true;
        };
        return result;
    }

    unsigned index;
    std::string nickname;
    Results& results;
    mp::ClientSession client;
    std::set<mp::PlayerId> visible;
    mp::PlayerId prior_id{};
    Clock::time_point next_frame{}, next_chat{};
    bool measuring{}, started{}, stopped{}, expected_disconnect{}, reconnecting{}, reconnected{};
};

template<class T>
bool read_number(std::string_view text, T& value)
{
    const auto parsed = std::from_chars(text.data(), text.data() + text.size(), value);
    return parsed.ec == std::errc{} && parsed.ptr == text.data() + text.size() && value != 0;
}

bool read_config(int argc, char** argv, Config& config)
{
    if (argc < 6 || argc > 7) return false;
    config.address = argv[1];
    if (!read_number(argv[2], config.port) || !read_number(argv[3], config.clients) ||
        config.clients > mp::max_players || !read_number(argv[4], config.seconds) ||
        (argc == 7 && !read_number(argv[6], config.workers)) || config.workers > 64) return false;
    const std::string_view scenario = argv[5];
    if (scenario == "sparse") config.scenario = Scenario::sparse;
    else if (scenario == "dense") config.scenario = Scenario::dense;
    else if (scenario == "churn") config.scenario = Scenario::churn;
    else if (scenario == "reconnect") config.scenario = Scenario::reconnect;
    else if (scenario == "mixed") config.scenario = Scenario::mixed;
    else return false;
    if ((config.scenario == Scenario::mixed || config.scenario == Scenario::reconnect) && config.seconds < 6) {
        return false;
    }
    config.workers = std::min(config.workers, config.clients);
    return true;
}

mp::PlayerState movement(unsigned index, std::chrono::milliseconds elapsed, Scenario scenario)
{
    const auto ms = elapsed.count();
    const auto single_position = static_cast<float>(ms % 1000) / 1000.0f;
    if (scenario == Scenario::dense) return {{single_position, 0, 0}, 0};
    if (scenario == Scenario::churn) {
        const auto epoch = static_cast<unsigned>(ms / 1000);
        const auto shifted = (index * (epoch % 2 ? 71u : 13u) + epoch * 83u) % 1009u;
        return {{static_cast<float>(shifted) * 5 + single_position, 0, 0}, 0};
    }
    return {{static_cast<float>(index % 32) * 25 + single_position,
             static_cast<float>(index / 32) * 25, 0}, 0};
}

void worker(const Config& config, unsigned worker_index, Clock::time_point launch, Clock::time_point measure,
            Results& results)
{
    std::vector<std::unique_ptr<VirtualPlayer>> players;
    for (unsigned index = worker_index; index < config.clients; index += config.workers) {
        players.push_back(std::make_unique<VirtualPlayer>(index, results));
    }
    const auto finish = measure + std::chrono::seconds(config.seconds);
    const auto reconnect_at = measure + std::chrono::seconds(config.seconds / 2);
    bool counted_ready = false;
    while (Clock::now() < finish) {
        const auto now = Clock::now();
        const auto since_launch = std::chrono::duration_cast<std::chrono::milliseconds>(now - launch);
        const auto since_measure = std::chrono::duration_cast<std::chrono::milliseconds>(now - measure);
        auto scenario = config.scenario;
        if (scenario == Scenario::mixed) {
            const auto phase = (std::max<std::int64_t>(0, since_measure.count()) / 30000) % 3;
            scenario = phase == 0 ? Scenario::dense : phase == 1 ? Scenario::churn : Scenario::sparse;
        }
        const bool measuring = now >= measure;
        for (const auto& entry : players) {
            auto& player = *entry;
            player.measuring = measuring;
            if (!player.started && since_launch >= std::chrono::milliseconds(player.index * 3)) {
                player.started = true;
                player.next_chat = measure + std::chrono::milliseconds(player.index * 50);
                if (!player.client.connect(config.address, config.port, player.nickname)) ++results.failures;
            }
            if (!player.started) continue;
            if (measuring && !counted_ready && player.client.player()) ++results.ready;

            if ((config.scenario == Scenario::reconnect || config.scenario == Scenario::mixed) &&
                now >= reconnect_at && player.index % 5 == 0 && !player.reconnected && !player.reconnecting) {
                player.reconnecting = true;
                player.expected_disconnect = true;
                player.client.disconnect();
            }

            player.client.tick();
            if (player.reconnecting && player.stopped) {
                player.reconnecting = false;
                player.reconnected = true;
                player.stopped = player.expected_disconnect = false;
                if (!player.client.connect(config.address, config.port, player.nickname)) ++results.failures;
            }
            if (!player.client.player() || player.reconnecting) continue;

            if (now >= player.next_frame) {
                player.client.send_state(movement(player.index, std::max(since_launch, 0ms), scenario));
                player.next_frame = now + 50ms;
            }
            if (measuring && player.index < 20 && now >= player.next_chat) {
                if (!player.client.send_chat("load profile")) ++results.failures;
                player.next_chat += 1s;
            }
        }
        counted_ready = measuring;
        std::this_thread::sleep_for(2ms);
    }

    for (const auto& player : players) {
        if (player->client.player()) ++results.active;
        player->measuring = false;
        player->expected_disconnect = true;
        player->client.disconnect();
    }
    const auto deadline = Clock::now() + 1500ms;
    while (Clock::now() < deadline) {
        bool pending = false;
        for (const auto& player : players) {
            if (!player->stopped && player->prior_id) {
                player->client.tick();
                pending = pending || !player->stopped;
            }
        }
        if (!pending) break;
        std::this_thread::sleep_for(2ms);
    }
}

}

int main(int argc, char** argv)
{
    Config config;
    if (!read_config(argc, argv, config)) {
        mp::CommandLineUsage("mp_load", {"ADDRESS", "PORT", "CLIENTS", "SECONDS", "sparse|dense|churn|reconnect|mixed", "[WORKERS]"}).print(std::cerr);
        return 2;
    }

    const auto launch = Clock::now() + 100ms;
    const auto measure = launch + 8s;
    std::vector<Results> results(config.workers);
    std::vector<std::thread> workers;
    workers.reserve(config.workers);
    for (unsigned i = 0; i < config.workers; ++i) {
        workers.emplace_back(worker, std::cref(config), i, launch, measure, std::ref(results[i]));
    }

    Results sum;
    for (unsigned i = 0; i < config.workers; ++i) {
        workers[i].join();
        const auto& next = results[i];
        sum.ready += next.ready;
        sum.active += next.active;
        sum.connects += next.connects;
        sum.reconnects += next.reconnects;
        sum.unexpected_disconnects += next.unexpected_disconnects;
        sum.failures += next.failures;
        sum.snapshots += next.snapshots;
        sum.chat += next.chat;
        sum.max_visible = std::max(sum.max_visible, next.max_visible);
    }

    std::cout << "clients=" << config.clients << " active_at_start=" << sum.ready
              << " active_at_end=" << sum.active << " connects=" << sum.connects
              << " reconnects=" << sum.reconnects << " unexpected_disconnects=" << sum.unexpected_disconnects
              << " failures=" << sum.failures << " render_callbacks=" << sum.snapshots
              << " chat_deliveries=" << sum.chat << " max_visible=" << sum.max_visible << '\n';

    const auto expected_visible = std::min<std::size_t>(config.clients - 1, mp::max_visible_players);
    const auto expected_reconnects = config.scenario == Scenario::reconnect || config.scenario == Scenario::mixed
        ? (config.clients + 4) / 5 : 0;
    return sum.ready == config.clients && sum.active == config.clients && !sum.unexpected_disconnects &&
           !sum.failures && sum.reconnects == expected_reconnects && sum.chat &&
           sum.max_visible == expected_visible && (!expected_visible || sum.snapshots) ? 0 : 1;
}
