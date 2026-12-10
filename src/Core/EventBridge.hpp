#pragma once

#include <atomic>
#include <cstdint>
#include <functional>
#include <string_view>
#include <vector>

#include <CloverNT/API/Events/Subscription.hpp>

#include "Core/PacketTypes.hpp"

namespace CloverNT {
class Logger;
namespace Event {
    template <bool Cancellable>
    class InterceptEventContext;
}
namespace Nt {
    struct Packet;
    struct O3Packet;
} // namespace Nt
} // namespace CloverNT

namespace PacketHelper::Core {

class RuleEngine;

class EventBridge {
public:
    using PacketForwarder     = std::function<void(const PacketView&)>;
    using CredentialForwarder = std::function<void(SessionCredential)>;

    EventBridge(RuleEngine&              rules,
                const std::atomic<bool>& capturingFlag,
                PacketForwarder          onPacket,
                CredentialForwarder      onCredential);

    bool subscribe(std::string_view pluginName, CloverNT::Logger* logger);
    void unsubscribe();

private:
    void onSsoLike(PacketKind kind, CloverNT::Nt::Packet& pkt, CloverNT::Event::InterceptEventContext<true>& ctx);
    void onO3Like(PacketKind kind, CloverNT::Nt::O3Packet& pkt, CloverNT::Event::InterceptEventContext<true>& ctx);

    RuleEngine&              mRules;
    const std::atomic<bool>& mCapturing;
    PacketForwarder          mForwardPacket;
    CredentialForwarder      mForwardCredential;
    CloverNT::Logger*        mLog{};

    std::vector<CloverNT::Event::ScopedSubscription> mSubscriptions;
    std::atomic<std::uint64_t>                       mCaptureSeq{0};
};

} // namespace PacketHelper::Core
