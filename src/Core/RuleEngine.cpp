#include "Core/RuleEngine.hpp"

#include <algorithm>

namespace PacketHelper::Core {
namespace {

    constexpr char lowerAscii(const char c) noexcept {
        return (c >= 'A' && c <= 'Z') ? static_cast<char>(c - 'A' + 'a') : c;
    }

    std::string toLower(const std::string_view value) {
        std::string out(value);
        for (char& c: out) {
            c = lowerAscii(c);
        }
        return out;
    }

    bool matches(const InterceptRule& rule, const std::string_view commandLower) noexcept {
        switch (rule.matchMode) {
        case MatchMode::Prefix:
            return commandLower.starts_with(rule.pattern);
        case MatchMode::Exact:
            return commandLower == rule.pattern;
        case MatchMode::Substring:
        default:
            return rule.pattern.empty() || commandLower.find(rule.pattern) != std::string_view::npos;
        }
    }

} // namespace

RuleEngine::RuleEngine() : mRules(std::make_shared<const std::vector<InterceptRule>>()) {}

void RuleEngine::setRules(std::vector<InterceptRule> rules) {
    bool anyActive = false;
    for (auto& r: rules) {
        r.pattern = toLower(r.pattern);
        if (r.enabled && r.kindMask != 0 && r.action != RuleAction::Observe) {
            anyActive = true;
        }
    }
    auto frozen = std::make_shared<const std::vector<InterceptRule>>(std::move(rules));
    {
        const std::lock_guard lock(mMutex);
        mRules = std::move(frozen);
    }
    mHasEnabledRules.store(anyActive, std::memory_order_release);
}

auto RuleEngine::snapshot() const noexcept -> std::shared_ptr<const std::vector<InterceptRule>> {
    const std::lock_guard lock(mMutex);
    return mRules;
}

auto RuleEngine::firstMatch(const PacketKind kind, const std::string_view command) const -> std::optional<Match> {
    if (!mHasEnabledRules.load(std::memory_order_acquire)) {
        return std::nullopt;
    }

    const auto rules = snapshot();
    if (!rules || rules->empty()) {
        return std::nullopt;
    }

    const auto       kindBit = static_cast<std::uint8_t>(1u << static_cast<unsigned>(kind));
    char             stackBuf[256];
    std::string      heapBuf;
    std::string_view commandLower;
    if (command.size() <= sizeof(stackBuf)) {
        for (std::size_t i = 0; i < command.size(); ++i) {
            stackBuf[i] = lowerAscii(command[i]);
        }
        commandLower = std::string_view(stackBuf, command.size());
    } else {
        heapBuf      = toLower(command);
        commandLower = heapBuf;
    }

    for (const InterceptRule& rule: *rules) {
        if (!rule.enabled || (rule.kindMask & kindBit) == 0) {
            continue;
        }
        if (matches(rule, commandLower)) {
            thread_local std::vector<std::uint8_t> tlPayload;
            if (rule.action == RuleAction::Replace) {
                tlPayload = rule.payload;
                return Match{rule.action, &tlPayload};
            }
            return Match{rule.action, nullptr};
        }
    }
    return std::nullopt;
}

bool RuleEngine::empty() const noexcept {
    if (!mHasEnabledRules.load(std::memory_order_acquire)) {
        const auto rules = snapshot();
        return !rules || rules->empty();
    }
    return false;
}

} // namespace PacketHelper::Core
