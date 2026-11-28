#include "enet_transport.hpp"
#include "protocol/packet_trace.hpp"

#include <mp/shared/types/ipv4.hpp>

#include <enet/enet.h>
#include <algorithm>

namespace mp {
namespace {

class EnetRuntime {
public:
    EnetRuntime() : ready(enet_initialize() == 0) {}
    ~EnetRuntime() { if (ready) enet_deinitialize(); }
    const bool ready;
};

bool address_for(const std::string& name, std::uint16_t port, ENetAddress& address)
{
    address = {ENET_HOST_ANY, port};
    if (is_ipv4_address(name)) return enet_address_set_host_ip(&address, name.c_str()) == 0;
    return enet_address_set_host(&address, name.c_str()) == 0;
}

void ENET_CALLBACK release_reliable_bytes(ENetPacket* packet)
{
    auto& bytes = *static_cast<std::size_t*>(packet->userData);
    bytes -= packet->dataLength;
}

}

void EnetTransport::DestroyHost::operator()(ENetHost* host) const noexcept
{
    enet_host_destroy(host);
}

bool EnetTransport::open(const ENetAddress* address, std::size_t slots, bool resources)
{
    static const EnetRuntime runtime;
    if (host_ || !runtime.ready) return false;
    reliable_bytes_.assign(slots, 0);
    host_.reset(enet_host_create(address, slots, wire::channel_count(resources), 0, 0));
    if (!host_) return false;
    host_->maximumPacketSize = max_packet_bytes;
    host_->maximumWaitingData = 32 * 1024;
    return true;
}

bool EnetTransport::listen(const std::string& name, std::uint16_t port, std::size_t slots, bool resources)
{
    ENetAddress address;
    return address_for(name, port, address) && open(&address, slots, resources);
}

PeerId EnetTransport::connect(const std::string& name, std::uint16_t port, bool resources)
{
    ENetAddress address;
    if (!address_for(name, port, address) || !open(nullptr, 1, resources)) return 0;
    auto* peer = enet_host_connect(host_.get(), &address, wire::channel_count(resources), 0);
    if (!peer) close();
    return peer ? 1 : 0;
}

bool EnetTransport::supports_resources(PeerId peer) const noexcept
{
    return host_ && peer && peer <= host_->peerCount &&
           host_->peers[peer - 1].channelCount > wire::base_channel_count;
}

int EnetTransport::poll(Event& event)
{
    if (!host_) return 0;
    ENetEvent native{};
    const auto result = enet_host_service(host_.get(), &native, 0);
    if (result <= 0) return result;
    event.peer = 1 + static_cast<PeerId>(native.peer - host_->peers);
    event.channel = native.channelID;
    event.reason = native.data;
    event.size = 0;
    event.resources = supports_resources(event.peer);
    switch (native.type) {
    case ENET_EVENT_TYPE_CONNECT: event.type = Event::Type::connected; return 1;
    case ENET_EVENT_TYPE_RECEIVE: {
        const std::unique_ptr<ENetPacket, decltype(&enet_packet_destroy)> packet(
            native.packet, enet_packet_destroy);
        event.type = Event::Type::received;
        if (packet->dataLength <= event.bytes.size()) {
            event.size = packet->dataLength;
            if (event.size) std::copy_n(packet->data, event.size, event.bytes.data());
        }
        return 1;
    }
    case ENET_EVENT_TYPE_DISCONNECT: event.type = Event::Type::disconnected; return 1;
    default: return 0;
    }
}

EnetTransport::Send EnetTransport::send(PeerId id, wire::Channel channel, const PacketWriter& writer)
{
    const auto& bytes = writer.bytes();
    const auto result = [&](Send status) {
        wire::trace_packet(packet_log_, "tx", channel, id, bytes.data(), bytes.size(), writer.trace(),
                           status == Send::sent ? "sent" : status == Send::queue_full ? "queue_full" : "failed",
                           writer.trace_kind());
        return status;
    };
    if (!host_ || !id || id > reliable_bytes_.size() || !writer.valid() || bytes.empty()) return result(Send::failed);
    auto* peer = &host_->peers[id - 1];
    if (static_cast<std::size_t>(channel) >= peer->channelCount) return result(Send::failed);
    const bool reliable = channel != wire::Channel::state;
    auto& pending = reliable_bytes_[id - 1];
    // Bulk resources share the reliable budget but must leave room for control and chat.
    const auto limit = channel == wire::Channel::resources ? reliable_limit / 2 : reliable_limit;
    if (reliable && (pending >= limit || bytes.size() > limit - pending)) return result(Send::queue_full);
    std::unique_ptr<ENetPacket, decltype(&enet_packet_destroy)> packet(
        enet_packet_create(bytes.data(), bytes.size(), reliable ? ENET_PACKET_FLAG_RELIABLE : 0),
        enet_packet_destroy);
    if (!packet) return result(Send::failed);
    if (reliable) {
        pending += bytes.size();
        packet->userData = &pending;
        packet->freeCallback = release_reliable_bytes;
    }
    if (enet_peer_send(peer, static_cast<std::uint8_t>(channel), packet.get()) != 0) return result(Send::failed);
    packet.release();
    return result(Send::sent);
}

void EnetTransport::disconnect(PeerId id, std::uint32_t reason, bool after_sending)
{
    if (!host_ || !id || id > reliable_bytes_.size()) return;
    auto* peer = &host_->peers[id - 1];
    if (after_sending) enet_peer_disconnect_later(peer, reason);
    else enet_peer_disconnect(peer, reason);
}

void EnetTransport::flush() { if (host_) enet_host_flush(host_.get()); }
void EnetTransport::close() { host_.reset(); }
std::uint16_t EnetTransport::port() const noexcept { return host_ ? host_->address.port : 0; }

EnetTransport::PeerQuality EnetTransport::peer_quality(PeerId peer) const noexcept
{
    if (!host_ || !peer || peer > host_->peerCount) return {};
    const auto& native = host_->peers[peer - 1];
    return {native.roundTripTime, static_cast<double>(native.packetLoss) / ENET_PEER_PACKET_LOSS_SCALE};
}

std::size_t EnetTransport::max_queue_bytes() const noexcept
{
    return reliable_bytes_.empty() ? 0 : *std::max_element(reliable_bytes_.begin(), reliable_bytes_.end());
}

std::pair<std::uint32_t, std::uint32_t> EnetTransport::take_udp_bytes() noexcept
{
    if (!host_) return {};
    const auto bytes = std::make_pair(host_->totalSentData, host_->totalReceivedData);
    host_->totalSentData = 0;
    host_->totalReceivedData = 0;
    return bytes;
}

}
