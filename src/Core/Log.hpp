#pragma once

#include <format>
#include <utility>

#include <CloverNT/API/Logger.hpp>

namespace PacketHelper::Core {

template <class... Args>
inline void
logAt(CloverNT::Logger* logger, const CloverNT::LogLevel level, std::format_string<Args...> fmt, Args&&... args) {
    if (logger == nullptr) {
        return;
    }
    logger->log(level, fmt, std::forward<Args>(args)...);
}

template <class... Args>
inline void logInfo(CloverNT::Logger* logger, std::format_string<Args...> fmt, Args&&... args) {
    logAt(logger, CloverNT::LogLevel::Info, fmt, std::forward<Args>(args)...);
}

template <class... Args>
inline void logWarn(CloverNT::Logger* logger, std::format_string<Args...> fmt, Args&&... args) {
    logAt(logger, CloverNT::LogLevel::Warning, fmt, std::forward<Args>(args)...);
}

template <class... Args>
inline void logError(CloverNT::Logger* logger, std::format_string<Args...> fmt, Args&&... args) {
    logAt(logger, CloverNT::LogLevel::Error, fmt, std::forward<Args>(args)...);
}

} // namespace PacketHelper::Core
