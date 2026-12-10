#pragma once

#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

#include "Core/PacketTypes.hpp"
#include "UI/UiBridge.hpp"

namespace PacketHelper::UI {

struct PacketRecord {
    std::uint64_t             captureId{};
    std::int64_t              tsUnixNanos{};
    PacketKind                kind{PacketKind::SsoRecv};
    std::uint32_t             seq{};
    EncryptionKind            enc{EncryptionKind::None};
    std::string               command;
    std::string               uin;
    std::vector<std::uint8_t> body;

    mutable char         cachedShortTime[16]{};
    mutable std::uint8_t cachedShortTimeLen{0};

    [[nodiscard]] bool isSend() const noexcept {
        return kind == PacketKind::SsoSend || kind == PacketKind::O3Send;
    }

    [[nodiscard]] bool isO3() const noexcept {
        return kind == PacketKind::O3Send || kind == PacketKind::O3Recv;
    }

    [[nodiscard]] std::string_view shortTimeView() const noexcept {
        if (cachedShortTimeLen == 0) {
            cachedShortTimeLen = static_cast<std::uint8_t>(Util::formatShortTimeInto(tsUnixNanos, cachedShortTime));
        }
        return std::string_view(cachedShortTime, cachedShortTimeLen);
    }

    [[nodiscard]] std::string_view directionText() const noexcept {
        return isSend() ? "↑ 发送" : "↓ 接收";
    }

    [[nodiscard]] std::string_view channelText() const noexcept {
        return isO3() ? "o3" : "SSO";
    }

    [[nodiscard]] std::string_view encText() const noexcept {
        switch (enc) {
        case EncryptionKind::D2Key:
            return "d2key";
        case EncryptionKind::ZeroKey:
            return "zero";
        case EncryptionKind::None:
        default:
            return "none";
        }
    }
};

[[nodiscard]] inline PacketRecord makeRecord(const PacketView& view) {
    PacketRecord record;
    record.captureId   = view.captureId;
    record.tsUnixNanos = static_cast<std::int64_t>(view.tsUnixNanos);
    record.kind        = view.kind;
    record.seq         = view.seq;
    record.enc         = view.enc;
    record.cachedShortTimeLen =
            static_cast<std::uint8_t>(Util::formatShortTimeInto(record.tsUnixNanos, record.cachedShortTime));
    record.command.assign(view.command.data(), view.command.size());
    record.uin.assign(view.uin.data(), view.uin.size());
    record.body.assign(view.body.begin(), view.body.end());
    return record;
}

} // namespace PacketHelper::UI
