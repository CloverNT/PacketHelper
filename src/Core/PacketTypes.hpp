#pragma once

#include <array>
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace PacketHelper {

enum class PacketKind : std::uint8_t {
    SsoSend = 0,
    SsoRecv = 1,
    O3Send  = 2,
    O3Recv  = 3,
};

enum class EncryptionKind : std::uint8_t {
    None    = 0,
    D2Key   = 1,
    ZeroKey = 2,
};

enum class RuleAction : std::uint8_t {
    Observe = 0,
    Drop    = 1,
    Replace = 2,
};

enum class MatchMode : std::uint8_t {
    Substring = 0,
    Prefix    = 1,
    Exact     = 2,
};

struct InterceptRule {
    std::uint8_t              kindMask{};
    MatchMode                 matchMode{MatchMode::Substring};
    std::string               pattern;
    RuleAction                action{RuleAction::Observe};
    std::vector<std::uint8_t> payload;
    bool                      enabled{true};
};

struct SessionCredential {
    bool                         valid{false};
    std::string                  uin;
    std::vector<std::uint8_t>    a2;
    std::vector<std::uint8_t>    d2;
    std::array<std::uint8_t, 16> d2Key{};
};

struct CallResponse {
    bool                      ok{false};
    std::uint32_t             seq{};
    std::string               command;
    std::vector<std::uint8_t> body;
};

struct PacketView {
    PacketKind                    kind{PacketKind::SsoRecv};
    std::uint64_t                 captureId{};
    std::uint64_t                 tsUnixNanos{};
    std::uint32_t                 seq{};
    EncryptionKind                enc{EncryptionKind::None};
    std::string_view              command;
    std::string_view              uin;
    std::span<const std::uint8_t> body;
};

class HostController {
public:
    virtual ~HostController() = default;

    [[nodiscard]] virtual bool                         ready() const noexcept                            = 0;
    [[nodiscard]] virtual std::optional<std::uint32_t> send(std::string_view              command,
                                                            std::span<const std::uint8_t> body) noexcept = 0;
    [[nodiscard]] virtual CallResponse
    call(std::string_view command, std::span<const std::uint8_t> body, std::uint32_t timeoutMs) noexcept       = 0;
    [[nodiscard]] virtual std::optional<SessionCredential> credential() const noexcept                         = 0;
    virtual void                                           setCaptureEnabled(bool enabled) noexcept            = 0;
    virtual void                                           setRules(std::vector<InterceptRule> rules) noexcept = 0;
};

} // namespace PacketHelper
