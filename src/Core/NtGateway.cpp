#include "Core/NtGateway.hpp"

#include <chrono>
#include <cstring>

#include <CloverNT/API/Nt/Packet.hpp>

namespace PacketHelper::Core {

using namespace CloverNT;

bool NtGateway::ready() noexcept {
    try {
        return Nt::ready();
    } catch (...) {
        return false;
    }
}

std::optional<std::uint32_t> NtGateway::send(const std::string_view              command,
                                             const std::span<const std::uint8_t> body) noexcept {
    try {
        const auto seq = Nt::send(command, body);
        if (!seq) {
            return std::nullopt;
        }
        return *seq;
    } catch (...) {
        return std::nullopt;
    }
}

CallResponse NtGateway::call(const std::string_view              command,
                             const std::span<const std::uint8_t> body,
                             const std::uint32_t                 timeoutMs) noexcept {
    CallResponse out;
    try {
        if (const auto resp = Nt::call(command, body, std::chrono::milliseconds{timeoutMs})) {
            out.ok      = true;
            out.seq     = resp->seq;
            out.command = resp->command;
            out.body.assign(resp->body.begin(), resp->body.end());
        }
    } catch (...) {}
    return out;
}

std::optional<SessionCredential> NtGateway::credential() noexcept {
    try {
        const auto cred = Nt::credential();
        if (!cred) {
            return std::nullopt;
        }
        SessionCredential out;
        out.valid = true;
        out.uin   = cred->uin;
        out.a2.assign(cred->a2.begin(), cred->a2.end());
        out.d2.assign(cred->d2.begin(), cred->d2.end());
        std::memcpy(out.d2Key.data(), cred->d2Key.data(), out.d2Key.size());
        return out;
    } catch (...) {
        return std::nullopt;
    }
}

} // namespace PacketHelper::Core
