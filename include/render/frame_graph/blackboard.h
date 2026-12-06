#pragma once

#include "render/frame_graph/linear_arena.h"

#include <atomic>
#include <cstddef>
#include <stdexcept>
#include <utility>
#include <vector>

namespace vulchovy::render::fg {

namespace detail {
inline std::size_t next_blackboard_type_id() noexcept {
    static std::atomic<std::size_t> counter{ 0 };
    return counter.fetch_add(1, std::memory_order_relaxed);
}

template <typename T>
std::size_t blackboard_type_id() noexcept {
    static const std::size_t id = next_blackboard_type_id();
    return id;
}
} // namespace detail

// Per-frame strongly typed O(1) blackboard backed by LinearArena.
class Blackboard {
public:
    Blackboard() = default;
    Blackboard(const Blackboard&)            = delete;
    Blackboard& operator=(const Blackboard&) = delete;

    template <typename T, typename... Args>
    T& add(Args&&... args) {
        const auto id = detail::blackboard_type_id<T>();
        if (id >= entries_.size()) entries_.resize(id + 1, nullptr);
        if (entries_[id] != nullptr) {
            throw std::logic_error("Blackboard entry of this type already exists");
        }
        T* ptr       = arena_.create<T>(std::forward<Args>(args)...);
        entries_[id] = ptr;
        return *ptr;
    }

    template <typename T, typename... Args>
    T& set(Args&&... args) {
        const auto id = detail::blackboard_type_id<T>();
        if (id >= entries_.size()) entries_.resize(id + 1, nullptr);
        T* ptr       = arena_.create<T>(std::forward<Args>(args)...);
        entries_[id] = ptr;
        return *ptr;
    }

    template <typename T>
    T& get() {
        T* ptr = try_get<T>();
        if (!ptr) throw std::out_of_range("Blackboard does not contain the requested type");
        return *ptr;
    }

    template <typename T>
    const T& get() const {
        const T* ptr = try_get<T>();
        if (!ptr) throw std::out_of_range("Blackboard does not contain the requested type");
        return *ptr;
    }

    template <typename T>
    T* try_get() noexcept {
        const auto id = detail::blackboard_type_id<T>();
        return id < entries_.size() ? static_cast<T*>(entries_[id]) : nullptr;
    }

    template <typename T>
    const T* try_get() const noexcept {
        const auto id = detail::blackboard_type_id<T>();
        return id < entries_.size() ? static_cast<const T*>(entries_[id]) : nullptr;
    }

    template <typename T>
    bool has() const noexcept {
        return try_get<T>() != nullptr;
    }

    void clear() noexcept {
        entries_.clear();
        arena_.reset();
    }

private:
    LinearArena        arena_{ 16u * 1024u };
    std::vector<void*> entries_;
};

} // namespace vulchovy::render::fg
