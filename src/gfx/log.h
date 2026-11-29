#pragma once

#include "gfx/device.h"

#include <format>
#include <utility>

namespace vulchovy::gfx::detail {

inline thread_local const LogSink* active_log = nullptr;

class LogScope {
public:
    explicit LogScope(const LogSink* sink) : previous_(active_log) {
        if (sink) active_log = sink;
    }
    ~LogScope() { active_log = previous_; }
    LogScope(const LogScope&) = delete;
    LogScope& operator=(const LogScope&) = delete;

private:
    const LogSink* previous_;
};

template<typename... Args>
void log(LogLevel level, std::format_string<Args...> format, Args&&... args) noexcept {
    if (!active_log || !*active_log) return;
    try {
        (*active_log)(level, std::format(format, std::forward<Args>(args)...));
    } catch (...) {
        // A host logger must not interrupt rendering or throw across a GL callback.
    }
}

} // namespace vulchovy::gfx::detail
