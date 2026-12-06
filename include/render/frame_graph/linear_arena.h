#pragma once

#include <cstddef>
#include <cstdint>
#include <memory>
#include <new>
#include <type_traits>
#include <utility>
#include <vector>

namespace vulchovy::render::fg {

// Per-frame monotonic bump allocator with LIFO destruction support.
// Retains backing blocks across reset() calls for zero-allocation steady-state frames.
class LinearArena {
public:
    static constexpr std::size_t kDefaultBlockSize = 64u * 1024u;

    explicit LinearArena(std::size_t block_size = kDefaultBlockSize) noexcept
        : block_size_(block_size > 0 ? block_size : kDefaultBlockSize) {}

    ~LinearArena() { reset(); }

    LinearArena(const LinearArena&)            = delete;
    LinearArena& operator=(const LinearArena&) = delete;
    LinearArena(LinearArena&&) noexcept        = default;
    LinearArena& operator=(LinearArena&&) noexcept = default;

    void* allocate(std::size_t size, std::size_t alignment) {
        if (size == 0) size = 1;
        if (alignment < alignof(std::max_align_t)) alignment = alignof(std::max_align_t);

        if (current_block_ < blocks_.size()) {
            if (void* ptr = try_alloc_in_block(blocks_[current_block_], size, alignment)) {
                return ptr;
            }
            // Advance to next pre-allocated block if available and large enough.
            while (++current_block_ < blocks_.size()) {
                blocks_[current_block_].offset = 0;
                if (void* ptr = try_alloc_in_block(blocks_[current_block_], size, alignment)) {
                    return ptr;
                }
            }
        }

        // Allocate a new block large enough for this request + alignment padding.
        const std::size_t alloc_size = (size + alignment > block_size_) ? (size + alignment) : block_size_;
        Block block;
        block.data   = std::make_unique<std::byte[]>(alloc_size);
        block.size   = alloc_size;
        block.offset = 0;
        blocks_.push_back(std::move(block));
        current_block_ = blocks_.size() - 1;
        return try_alloc_in_block(blocks_[current_block_], size, alignment);
    }

    template <typename T, typename... Args>
    T* create(Args&&... args) {
        void* mem = allocate(sizeof(T), alignof(T));
        T* obj    = std::construct_at(static_cast<T*>(mem), std::forward<Args>(args)...);
        if constexpr (!std::is_trivially_destructible_v<T>) {
            auto* node   = static_cast<DestructorNode*>(allocate(sizeof(DestructorNode), alignof(DestructorNode)));
            node->ptr    = obj;
            node->invoke = [](void* p) noexcept { std::destroy_at(static_cast<T*>(p)); };
            node->next   = destructors_;
            destructors_ = node;
        }
        return obj;
    }

    void reset() noexcept {
        while (destructors_ != nullptr) {
            DestructorNode* node = destructors_;
            destructors_         = node->next;
            node->invoke(node->ptr);
        }
        for (auto& block : blocks_) {
            block.offset = 0;
        }
        current_block_ = 0;
    }

private:
    struct Block {
        std::unique_ptr<std::byte[]> data;
        std::size_t                  size   = 0;
        std::size_t                  offset = 0;
    };

    struct DestructorNode {
        void*           ptr    = nullptr;
        void          (*invoke)(void*) noexcept = nullptr;
        DestructorNode* next   = nullptr;
    };

    static void* try_alloc_in_block(Block& block, std::size_t size, std::size_t alignment) noexcept {
        void* ptr         = block.data.get() + block.offset;
        std::size_t space = block.size - block.offset;
        if (std::align(alignment, size, ptr, space) == nullptr) {
            return nullptr;
        }
        block.offset = static_cast<std::size_t>(static_cast<std::byte*>(ptr) - block.data.get()) + size;
        return ptr;
    }

    std::size_t        block_size_    = kDefaultBlockSize;
    std::vector<Block> blocks_;
    std::size_t        current_block_ = 0;
    DestructorNode*    destructors_   = nullptr;
};

} // namespace vulchovy::render::fg
