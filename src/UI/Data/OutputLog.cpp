#include "Data/OutputLog.hpp"

#include <CloverUIKit/Util/Utf.hpp>

namespace PacketHelper::UI {

OutputLog& OutputLog::instance() {
    static OutputLog sLog;
    return sLog;
}

void OutputLog::write(const Source source, std::string text) {
    mEntries.push_back(Entry{Util::formatNowShort(), source, std::move(text)});
    while (mEntries.size() > kMaxEntries) {
        mEntries.pop_front();
    }
    if (mOnChange) {
        mOnChange();
    }
}

void OutputLog::clear() {
    mEntries.clear();
    if (mOnChange) {
        mOnChange();
    }
}

std::string_view OutputLog::sourceName(const Source source) noexcept {
    switch (source) {
    case Source::Send:
        return "发送";
    case Source::Protocol:
        return "协议";
    case Source::Rules:
        return "规则";
    case Source::General:
    default:
        return "常规";
    }
}

} // namespace PacketHelper::UI
