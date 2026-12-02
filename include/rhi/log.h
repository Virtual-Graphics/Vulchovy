#pragma once

#include <format>
#include <functional>
#include <string_view>
#include <utility>

namespace vulchovy::rhi {

enum class LogLevel { Trace, Debug, Info, Warning, Error };

// The message is valid only during the callback.
using LogSink = std::function<void(LogLevel, std::string_view)>;

// Formats and forwards messages to a host-provided sink.
class Logger {
public:
    Logger() = default;
    explicit Logger(LogSink sink, LogLevel min_level = LogLevel::Trace)
            : sink_(std::move(sink)), min_level_(min_level) {}

    bool has_sink() const noexcept { return static_cast<bool>(sink_); }
    bool enabled(LogLevel level) const noexcept {
        return sink_ && static_cast<int>(level) >= static_cast<int>(min_level_);
    }

    void write(LogLevel level, std::string_view message) const noexcept {
        if (!enabled(level)) return;
        try {
            sink_(level, message);
        } catch (...) {
            // A host logger must not interrupt rendering or throw across a GL callback.
        }
    }

    template<typename... Args>
    void log(LogLevel level, std::format_string<Args...> format, Args&&... args) const noexcept {
        if (!enabled(level)) return;
        try {
            sink_(level, std::format(format, std::forward<Args>(args)...));
        } catch (...) {
            // A host logger must not interrupt rendering or throw across a GL callback.
        }
    }

    template<typename... Args>
    void trace(std::format_string<Args...> format, Args&&... args) const noexcept {
        log(LogLevel::Trace, format, std::forward<Args>(args)...);
    }

    template<typename... Args>
    void debug(std::format_string<Args...> format, Args&&... args) const noexcept {
        log(LogLevel::Debug, format, std::forward<Args>(args)...);
    }

    template<typename... Args>
    void info(std::format_string<Args...> format, Args&&... args) const noexcept {
        log(LogLevel::Info, format, std::forward<Args>(args)...);
    }

    template<typename... Args>
    void warning(std::format_string<Args...> format, Args&&... args) const noexcept {
        log(LogLevel::Warning, format, std::forward<Args>(args)...);
    }

    template<typename... Args>
    void error(std::format_string<Args...> format, Args&&... args) const noexcept {
        log(LogLevel::Error, format, std::forward<Args>(args)...);
    }

private:
    LogSink sink_;
    LogLevel min_level_ = LogLevel::Trace;
};

// Installs the process-wide logger used by rhi::log::*.
void set_logger(Logger logger);
void clear_logger();

namespace log {

bool has_logger() noexcept;
bool enabled(LogLevel level) noexcept;
void write(LogLevel level, std::string_view message) noexcept;

template<typename... Args>
void trace(std::format_string<Args...> format, Args&&... args) noexcept {
    if (!enabled(LogLevel::Trace)) return;
    try {
        write(LogLevel::Trace, std::format(format, std::forward<Args>(args)...));
    } catch (...) {
    }
}

template<typename... Args>
void debug(std::format_string<Args...> format, Args&&... args) noexcept {
    if (!enabled(LogLevel::Debug)) return;
    try {
        write(LogLevel::Debug, std::format(format, std::forward<Args>(args)...));
    } catch (...) {
    }
}

template<typename... Args>
void info(std::format_string<Args...> format, Args&&... args) noexcept {
    if (!enabled(LogLevel::Info)) return;
    try {
        write(LogLevel::Info, std::format(format, std::forward<Args>(args)...));
    } catch (...) {
    }
}

template<typename... Args>
void warning(std::format_string<Args...> format, Args&&... args) noexcept {
    if (!enabled(LogLevel::Warning)) return;
    try {
        write(LogLevel::Warning, std::format(format, std::forward<Args>(args)...));
    } catch (...) {
    }
}

template<typename... Args>
void error(std::format_string<Args...> format, Args&&... args) noexcept {
    if (!enabled(LogLevel::Error)) return;
    try {
        write(LogLevel::Error, std::format(format, std::forward<Args>(args)...));
    } catch (...) {
    }
}

} // namespace log
} // namespace vulchovy::rhi
