#pragma once

#include <cstdint>
#include <optional>
#include <span>
#include <string_view>

#include "Core/PacketTypes.hpp"

namespace PacketHelper::Core {

struct NtGateway {
    [[nodiscard]] static bool                         ready() noexcept;
    [[nodiscard]] static std::optional<std::uint32_t> send(std::string_view              command,
                                                           std::span<const std::uint8_t> body) noexcept;
    [[nodiscard]] static CallResponse
    call(std::string_view command, std::span<const std::uint8_t> body, std::uint32_t timeoutMs) noexcept;
    [[nodiscard]] static std::optional<SessionCredential> credential() noexcept;
};

} // namespace PacketHelper::Core
