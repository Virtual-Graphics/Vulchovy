#include "rhi/log.h"

#include <memory>
#include <mutex>
#include <utility>

namespace vulchovy::rhi {
namespace {

std::mutex& logger_mutex() {
    static std::mutex mutex;
    return mutex;
}

std::shared_ptr<const Logger>& logger_storage() {
    static std::shared_ptr<const Logger> logger;
    return logger;
}

} // namespace

void set_logger(Logger logger) {
    auto next = std::make_shared<const Logger>(std::move(logger));
    std::lock_guard<std::mutex> lock(logger_mutex());
    logger_storage() = std::move(next);
}

void clear_logger() {
    std::lock_guard<std::mutex> lock(logger_mutex());
    logger_storage().reset();
}

namespace log {

bool has_logger() noexcept {
    std::lock_guard<std::mutex> lock(logger_mutex());
    return static_cast<bool>(logger_storage());
}

bool enabled(LogLevel level) noexcept {
    std::lock_guard<std::mutex> lock(logger_mutex());
    const auto& logger = logger_storage();
    return logger && logger->enabled(level);
}

void write(LogLevel level, std::string_view message) noexcept {
    std::shared_ptr<const Logger> logger;
    {
        std::lock_guard<std::mutex> lock(logger_mutex());
        logger = logger_storage();
    }
    if (logger) logger->write(level, message);
}

} // namespace log
} // namespace vulchovy::rhi
