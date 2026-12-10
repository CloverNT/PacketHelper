#include "Core/EventBridge.hpp"

#include <chrono>
#include <cstring>
#include <utility>

#include <CloverNT/API/Events/BuiltInEvents.hpp>
#include <CloverNT/API/Events/EventBus.hpp>
#include <CloverNT/API/Logger.hpp>
#include <CloverNT/API/Nt/Packet.hpp>

#include "Core/Log.hpp"
#include "Core/RuleEngine.hpp"

namespace PacketHelper::Core {
namespace {

    using namespace CloverNT;

    std::uint64_t nowNanos() noexcept {
        return static_cast<std::uint64_t>(std::chrono::duration_cast<std::chrono::nanoseconds>(
                                                  std::chrono::system_clock::now().time_since_epoch())
                                                  .count());
    }

    bool dropAllowed(const PacketKind kind) noexcept {
        return kind != PacketKind::O3Recv;
    }

    bool replaceAllowed(const PacketKind kind) noexcept {
        return kind == PacketKind::SsoSend || kind == PacketKind::O3Send;
    }

} // namespace

EventBridge::EventBridge(RuleEngine&              rules,
                         const std::atomic<bool>& capturingFlag,
                         PacketForwarder          onPacket,
                         CredentialForwarder      onCredential)
    : mRules(rules),
      mCapturing(capturingFlag),
      mForwardPacket(std::move(onPacket)),
      mForwardCredential(std::move(onCredential)) {}

void EventBridge::onSsoLike(const PacketKind kind, Nt::Packet& pkt, Event::InterceptEventContext<true>& ctx) {
    try {
        if (const auto match = mRules.firstMatch(kind, pkt.command)) {
            if (match->action == RuleAction::Drop && dropAllowed(kind)) {
                (void) ctx.cancel();
            } else if (match->action == RuleAction::Replace && replaceAllowed(kind) && match->payload != nullptr) {
                pkt.body.assign(match->payload->begin(), match->payload->end());
            }
        }

        if (!mCapturing.load(std::memory_order_acquire)) {
            return;
        }

        PacketView view{};
        view.kind        = kind;
        view.captureId   = mCaptureSeq.fetch_add(1, std::memory_order_relaxed);
        view.tsUnixNanos = nowNanos();
        view.seq         = pkt.seq;
        view.enc         = static_cast<EncryptionKind>(pkt.encryption);
        view.command     = pkt.command;
        view.uin         = pkt.uin;
        view.body        = pkt.body;
        mForwardPacket(view);
    } catch (...) {}
}

void EventBridge::onO3Like(const PacketKind kind, Nt::O3Packet& pkt, Event::InterceptEventContext<true>& ctx) {
    try {
        if (const auto match = mRules.firstMatch(kind, pkt.command)) {
            if (match->action == RuleAction::Drop && dropAllowed(kind)) {
                (void) ctx.cancel();
            } else if (match->action == RuleAction::Replace && replaceAllowed(kind) && match->payload != nullptr) {
                pkt.body.assign(match->payload->begin(), match->payload->end());
            }
        }

        if (!mCapturing.load(std::memory_order_acquire)) {
            return;
        }

        PacketView view{};
        view.kind        = kind;
        view.captureId   = mCaptureSeq.fetch_add(1, std::memory_order_relaxed);
        view.tsUnixNanos = nowNanos();
        view.seq         = 0;
        view.enc         = EncryptionKind::None;
        view.command     = pkt.command;
        view.body        = pkt.body;
        mForwardPacket(view);
    } catch (...) {}
}

bool EventBridge::subscribe(const std::string_view pluginName, CloverNT::Logger* const logger) {
    mLog = logger;
    unsubscribe();

    bool       allOk = true;
    const auto add   = [&](auto expected, const char* what) {
        if (expected) {
            mSubscriptions.push_back(std::move(*expected));
        } else {
            allOk = false;
            logWarn(mLog, "Failed to subscribe to {}: {}", what, expected.error().message);
        }
    };

    add(Event::EventBus::on<Event::Events::PacketSend>(
                [this](Nt::Packet& pkt, Event::InterceptEventContext<true>& ctx) {
                    onSsoLike(PacketKind::SsoSend, pkt, ctx);
                },
                Event::EventPriority::High,
                pluginName),
        "PacketSend");
    add(Event::EventBus::on<Event::Events::PacketRecv>(
                [this](Nt::Packet& pkt, Event::InterceptEventContext<true>& ctx) {
                    onSsoLike(PacketKind::SsoRecv, pkt, ctx);
                },
                Event::EventPriority::High,
                pluginName),
        "PacketRecv");
    add(Event::EventBus::on<Event::Events::O3Send>(
                [this](Nt::O3Packet& pkt, Event::InterceptEventContext<true>& ctx) {
                    onO3Like(PacketKind::O3Send, pkt, ctx);
                },
                Event::EventPriority::High,
                pluginName),
        "O3Send");
    add(Event::EventBus::on<Event::Events::O3Recv>(
                [this](Nt::O3Packet& pkt, Event::InterceptEventContext<true>& ctx) {
                    onO3Like(PacketKind::O3Recv, pkt, ctx);
                },
                Event::EventPriority::High,
                pluginName),
        "O3Recv");
    add(Event::EventBus::monitor<Event::Events::Credential>(
                [this](const Nt::Credential& cred) {
                    try {
                        SessionCredential copy;
                        copy.valid = true;
                        copy.uin   = cred.uin;
                        copy.a2.assign(cred.a2.begin(), cred.a2.end());
                        copy.d2.assign(cred.d2.begin(), cred.d2.end());
                        std::memcpy(copy.d2Key.data(), cred.d2Key.data(), copy.d2Key.size());
                        mForwardCredential(std::move(copy));
                    } catch (...) {}
                },
                pluginName),
        "Credential");

    return allOk;
}

void EventBridge::unsubscribe() {
    mSubscriptions.clear();
}

} // namespace PacketHelper::Core
