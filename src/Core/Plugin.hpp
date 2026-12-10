#pragma once

#include <atomic>
#include <cstdint>
#include <optional>
#include <span>
#include <string_view>
#include <vector>

#include <CloverNT/API/Plugin/PluginBase.hpp>

#include "Core/EventBridge.hpp"
#include "Core/PacketTypes.hpp"
#include "Core/RuleEngine.hpp"
#include "UI/UiApp.hpp"

namespace CloverNT {
class Logger;
}

namespace PacketHelper::Core {

class PacketHelperPlugin final : public CloverNT::Plugin::PluginBase, public HostController {
public:
    PacketHelperPlugin();

    bool load();
    bool unload();

    [[nodiscard]] bool                         ready() const noexcept override;
    [[nodiscard]] std::optional<std::uint32_t> send(std::string_view              command,
                                                    std::span<const std::uint8_t> body) noexcept override;
    [[nodiscard]] CallResponse
    call(std::string_view command, std::span<const std::uint8_t> body, std::uint32_t timeoutMs) noexcept override;
    [[nodiscard]] std::optional<SessionCredential> credential() const noexcept override;
    void                                           setCaptureEnabled(bool enabled) noexcept override;
    void                                           setRules(std::vector<InterceptRule> rules) noexcept override;

private:
    void forwardPacket(const PacketView& packet) noexcept;
    void forwardCredential(SessionCredential credential) noexcept;

    CloverNT::Logger* mLog{};
    UI::UiApp         mUi;
    RuleEngine        mRules;
    EventBridge       mBridge;

    std::atomic<bool> mCapturing{false};
    std::atomic<bool> mUiAlive{false};
};

} // namespace PacketHelper::Core
