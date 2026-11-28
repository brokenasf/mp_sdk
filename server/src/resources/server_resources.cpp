#include "server_resources.hpp"

#include "protocol/message_codec.hpp"

#include <algorithm>

namespace mp {
namespace {

constexpr auto transfer_timeout = std::chrono::seconds(30);
constexpr std::size_t packets_per_tick = 64;
constexpr std::size_t packets_per_peer = 8;

}

ServerResources::ServerResources(std::filesystem::path configuration_path, Callbacks callbacks, bool trace_packets)
    : configuration_path_(std::move(configuration_path)), trace_packets_(trace_packets), callbacks_(std::move(callbacks)) {}

std::future<ServerResources::Prepared> ServerResources::prepare()
{
    if (!worker_) worker_ = std::make_unique<resource::Worker>();
    return worker_->submit([path = configuration_path_] {
        auto configuration = resource::read_config(path);
        auto plan = resource::read_plan(configuration);
        return Prepared{std::move(configuration), std::move(plan)};
    });
}

ServerResources::Prepared ServerResources::prepare_start()
{
    return prepare().get();
}

bool ServerResources::request_reload()
{
    if (!configured() || reload_.valid()) return false;
    reload_ = prepare();
    return reload_.valid();
}

std::optional<ServerResources::Prepared> ServerResources::poll_reload()
{
    if (!reload_.valid() || reload_.wait_for(std::chrono::seconds::zero()) != std::future_status::ready) return {};
    return reload_.get();
}

void ServerResources::publish(resource::Plan&& plan)
{
    publication_.emplace(Publication{std::move(plan.catalog_bytes), std::move(plan.files)});
    if (!++generation_) ++generation_;
}

void ServerResources::unpublish()
{
    publication_.reset();
    transfers_.clear();
    pending_.clear();
}

void ServerResources::stop()
{
    unpublish();
    reload_ = {};
    worker_.reset();
}

void ServerResources::join(PlayerId id, Clock::time_point now)
{
    if (!publication_) return;
    auto [entry, inserted] = transfers_.try_emplace(id);
    if (inserted) {
        entry->second.deadline = now + transfer_timeout;
        pending_.push_back(id);
    }
}

void ServerResources::forget(PlayerId id)
{
    if (transfers_.erase(id)) {
        pending_.erase(std::remove(pending_.begin(), pending_.end(), id), pending_.end());
    }
}

bool ServerResources::catalog_sent(PlayerId id) const
{
    if (!publication_) return false;
    const auto transfer = transfers_.find(id);
    return transfer != transfers_.end() && transfer->second.catalog_offset == publication_->catalog.size();
}

bool ServerResources::ready(PlayerId id) const
{
    const auto transfer = transfers_.find(id);
    return transfer != transfers_.end() && transfer->second.ready;
}

bool ServerResources::expired(PlayerId id, Clock::time_point now) const
{
    const auto transfer = transfers_.find(id);
    return transfer != transfers_.end() && !transfer->second.ready && now >= transfer->second.deadline;
}

ServerResources::Transfer* ServerResources::available_transfer(PlayerId id, std::uint32_t generation)
{
    if (!publication_ || generation != generation_) return nullptr;
    const auto found = transfers_.find(id);
    if (found == transfers_.end()) return nullptr;
    auto& transfer = found->second;
    if (transfer.catalog_offset != publication_->catalog.size() || transfer.file || transfer.pending_ack || transfer.ready)
        return nullptr;
    return &transfer;
}

bool ServerResources::request_file(PlayerId id, const wire::ResourceFileRequest& request, Clock::time_point now)
{
    auto* transfer = available_transfer(id, request.generation);
    if (!transfer || request.index < transfer->next_file || request.index >= publication_->files.size()) return false;
    transfer->next_file = request.index + 1;
    transfer->file = request.index;
    transfer->file_offset = 0;
    transfer->deadline = now + transfer_timeout;
    pending_.push_back(id);
    return true;
}

bool ServerResources::acknowledge(PlayerId id, const wire::ResourceReady& request, Clock::time_point now)
{
    auto* transfer = available_transfer(id, request.generation);
    if (!transfer) return false;
    transfer->pending_ack = true;
    transfer->deadline = now + transfer_timeout;
    pending_.push_back(id);
    return true;
}

bool ServerResources::send_pending(PlayerId id, Transfer& transfer, Clock::time_point now, std::size_t& budget)
{
    for (std::size_t sent = 0; sent < packets_per_peer && budget; ++sent) {
        const bool catalog = transfer.catalog_offset < publication_->catalog.size();
        PacketWriter packet;
        std::uint32_t next{};
        bool file_done = false;
        if (catalog) {
            const auto offset = transfer.catalog_offset;
            const auto& data = publication_->catalog;
            auto bytes = data.substr(offset, wire::resource_chunk_bytes);
            next = offset + static_cast<std::uint32_t>(bytes.size());
            packet = pack(wire::ResourceCatalogChunk{generation_, static_cast<std::uint32_t>(data.size()),
                                                           offset, std::move(bytes)});
        } else if (transfer.file) {
            const auto offset = transfer.file_offset;
            const auto index = *transfer.file;
            const auto& data = publication_->files[index];
            auto bytes = data.substr(offset, wire::resource_chunk_bytes);
            next = offset + static_cast<std::uint32_t>(bytes.size());
            file_done = next == data.size();
            packet = pack(wire::ResourceFileChunk{generation_, index, offset, std::move(bytes)});
        } else if (transfer.pending_ack) {
            packet = pack(wire::ResourceReady{generation_});
        } else return false;

        switch (callbacks_.send(id, packet)) {
        case Delivery::backpressure: return true;
        case Delivery::failed:
            callbacks_.failed(id);
            return false;
        case Delivery::sent: break;
        }
        --budget;
        transfer.deadline = now + transfer_timeout;
        if (catalog) transfer.catalog_offset = next;
        else if (transfer.file) {
            if (file_done) transfer.file.reset();
            else transfer.file_offset = next;
        } else {
            transfer.pending_ack = false;
            transfer.ready = true;
            // ACK enters the channel before scripts can send their own messages.
            callbacks_.ready(id);
            return false;
        }
    }
    return transfer.catalog_offset < publication_->catalog.size() || transfer.file || transfer.pending_ack;
}

void ServerResources::pump(Clock::time_point now)
{
    if (!publication_) return;
    auto budget = packets_per_tick;
    for (auto remaining = pending_.size(); remaining && budget && !pending_.empty(); --remaining) {
        const auto id = pending_.front();
        pending_.pop_front();
        const auto found = transfers_.find(id);
        if (found != transfers_.end() && send_pending(id, found->second, now, budget)) pending_.push_back(id);
    }
}

}
