#pragma once

#include <atomic>
#include <cstdint>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "Core/PacketTypes.hpp"

namespace PacketHelper::Core {

class RuleEngine {
public:
    struct Match {
        RuleAction                       action{RuleAction::Observe};
        const std::vector<std::uint8_t>* payload{nullptr};
    };

    RuleEngine();

    void setRules(std::vector<InterceptRule> rules);

    [[nodiscard]] auto firstMatch(PacketKind kind, std::string_view command) const -> std::optional<Match>;
    [[nodiscard]] bool empty() const noexcept;

private:
    std::shared_ptr<const std::vector<InterceptRule>> snapshot() const noexcept;

    mutable std::mutex                                mMutex;
    std::shared_ptr<const std::vector<InterceptRule>> mRules;
    std::atomic<bool>                                 mHasEnabledRules{false};
};

} // namespace PacketHelper::Core
