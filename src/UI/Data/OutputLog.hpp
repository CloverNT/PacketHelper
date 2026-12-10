#pragma once

#include <cstddef>
#include <cstdint>
#include <deque>
#include <functional>
#include <string>
#include <string_view>

#include "UI/UiBridge.hpp"

namespace PacketHelper::UI {

class OutputLog {
public:
    enum class Source : std::uint8_t { General = 0, Send = 1, Protocol = 2, Rules = 3 };

    struct Entry {
        std::string time;
        Source      source{Source::General};
        std::string text;
    };

    static constexpr std::size_t kMaxEntries = 5000;

    static OutputLog& instance();

    void write(Source source, std::string text);
    void clear();

    [[nodiscard]] const std::deque<Entry>& entries() const noexcept {
        return mEntries;
    }
    [[nodiscard]] static std::string_view sourceName(Source source) noexcept;

    void setListener(std::function<void()> onChange) {
        mOnChange = std::move(onChange);
    }

private:
    std::deque<Entry>     mEntries;
    std::function<void()> mOnChange;
};

inline void logGeneral(std::string text) {
    OutputLog::instance().write(OutputLog::Source::General, std::move(text));
}
inline void logSend(std::string text) {
    OutputLog::instance().write(OutputLog::Source::Send, std::move(text));
}
inline void logProtocol(std::string text) {
    OutputLog::instance().write(OutputLog::Source::Protocol, std::move(text));
}
inline void logRules(std::string text) {
    OutputLog::instance().write(OutputLog::Source::Rules, std::move(text));
}

} // namespace PacketHelper::UI
