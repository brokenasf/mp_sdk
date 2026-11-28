#pragma once

#include "protocol/messages/resource.hpp"
#include "protocol/message_codec.hpp"
#include "resources/resource_store.hpp"

#include <mp/shared/types/player_id.hpp>

#include <chrono>
#include <deque>
#include <filesystem>
#include <functional>
#include <future>
#include <memory>
#include <optional>
#include <string>
#include <unordered_map>
#include <vector>

namespace mp {

class ServerResources {
public:
    using Clock = std::chrono::steady_clock;
    enum class Delivery { sent, backpressure, failed };

    struct Callbacks {
        std::function<Delivery(PlayerId, const PacketWriter&)> send;
        std::function<void(PlayerId)> ready;
        std::function<void(PlayerId)> failed;
    };

    struct Prepared {
        resource::Config configuration;
        resource::Plan plan;
    };

    ServerResources(std::filesystem::path configuration_path, Callbacks callbacks, bool trace_packets);

    bool configured() const noexcept { return !configuration_path_.empty(); }
    bool admitting() const noexcept { return publication_.has_value(); }
    std::uint32_t generation() const noexcept { return generation_; }
    Prepared prepare_start();
    bool request_reload();
    std::optional<Prepared> poll_reload();
    void publish(resource::Plan&& plan);
    void unpublish();
    void stop();

    void join(PlayerId id, Clock::time_point now);
    void forget(PlayerId id);
    bool catalog_sent(PlayerId id) const;
    bool ready(PlayerId id) const;
    bool expired(PlayerId id, Clock::time_point now) const;
    bool request_file(PlayerId id, const wire::ResourceFileRequest& request, Clock::time_point now);
    bool acknowledge(PlayerId id, const wire::ResourceReady& request, Clock::time_point now);
    void pump(Clock::time_point now);

private:
    template<class T> PacketWriter pack(const T& value) const { return wire::pack(value, trace_packets_); }

    struct Publication {
        std::string catalog;
        std::vector<std::string> files;
    };

    struct Transfer {
        Clock::time_point deadline;
        std::uint32_t catalog_offset{};
        std::optional<std::uint32_t> file;
        std::uint32_t next_file{};
        std::uint32_t file_offset{};
        bool pending_ack{};
        bool ready{};
    };

    std::future<Prepared> prepare();
    Transfer* available_transfer(PlayerId id, std::uint32_t generation);
    bool send_pending(PlayerId id, Transfer& transfer, Clock::time_point now, std::size_t& budget);

    std::filesystem::path configuration_path_;
    const bool trace_packets_;
    Callbacks callbacks_;
    std::unique_ptr<resource::Worker> worker_;
    std::future<Prepared> reload_;
    std::optional<Publication> publication_;
    std::unordered_map<PlayerId, Transfer> transfers_;
    std::deque<PlayerId> pending_;
    std::uint32_t generation_{};
};

}
