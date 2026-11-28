#include "enet_transport.hpp"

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

bool EnetTransport::open(const ENetAddress* address, std::size_t slots)
{
    static const EnetRuntime runtime;
    if (host_ || !runtime.ready) return false;
    reliable_bytes_.assign(slots, 0);
    host_.reset(enet_host_create(address, slots, static_cast<std::size_t>(wire::Channel::count), 0, 0));
    if (!host_) return false;
    host_->maximumPacketSize = max_packet_bytes;
    host_->maximumWaitingData = 32 * 1024;
    return true;
}

bool EnetTransport::listen(const std::string& name, std::uint16_t port, std::size_t slots)
{
    ENetAddress address;
    return address_for(name, port, address) && open(&address, slots);
}

PeerId EnetTransport::connect(const std::string& name, std::uint16_t port)
{
    ENetAddress address;
    if (!address_for(name, port, address) || !open(nullptr, 1)) return 0;
    auto* peer = enet_host_connect(host_.get(), &address, static_cast<std::size_t>(wire::Channel::count), 0);
    if (!peer) close();
    return peer ? 1 : 0;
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
    if (!host_ || !id || id > reliable_bytes_.size() || !writer.valid() || bytes.empty()) return Send::failed;
    auto* peer = &host_->peers[id - 1];
    const bool reliable = channel != wire::Channel::state;
    auto& pending = reliable_bytes_[id - 1];
    if (reliable && bytes.size() > reliable_limit - pending) return Send::queue_full;
    std::unique_ptr<ENetPacket, decltype(&enet_packet_destroy)> packet(
        enet_packet_create(bytes.data(), bytes.size(), reliable ? ENET_PACKET_FLAG_RELIABLE : 0),
        enet_packet_destroy);
    if (!packet) return Send::failed;
    if (reliable) {
        pending += bytes.size();
        packet->userData = &pending;
        packet->freeCallback = release_reliable_bytes;
    }
    if (enet_peer_send(peer, static_cast<std::uint8_t>(channel), packet.get()) != 0) return Send::failed;
    packet.release();
    return Send::sent;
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
