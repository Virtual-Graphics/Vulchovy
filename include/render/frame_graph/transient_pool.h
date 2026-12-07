#pragma once

#include "rhi/buffer.h"
#include "rhi/image.h"
#include "rhi/image_view.h"

#include <cstdint>
#include <functional>
#include <memory>
#include <unordered_map>
#include <vector>

namespace vulchovy::rhi {
class Device;
} // namespace vulchovy::rhi

namespace vulchovy::render::fg {

// Cross-frame transient resource pool & ImageView cache.
class TransientPool {
public:
    using DeferReleaseFn = std::function<void(std::shared_ptr<const void>)>;

    static constexpr std::uint64_t kDefaultUnusedTTL = 4;

    explicit TransientPool(rhi::Device& device, std::uint64_t unused_ttl_frames = kDefaultUnusedTTL) noexcept
        : device_(device), unused_ttl_frames_(unused_ttl_frames) {}
    ~TransientPool() { clear(); }

    TransientPool(const TransientPool&)            = delete;
    TransientPool& operator=(const TransientPool&) = delete;

    rhi::Device& device() noexcept { return device_; }

    void begin_frame(std::uint64_t frame_index, DeferReleaseFn defer_release = {});

    std::shared_ptr<rhi::Image>     acquire_image(const rhi::ImageDesc& desc);
    void                            release_image(std::shared_ptr<rhi::Image> image);
    std::shared_ptr<rhi::Buffer>    acquire_buffer(const rhi::BufferDesc& desc);
    void                            release_buffer(std::shared_ptr<rhi::Buffer> buffer);
    std::shared_ptr<rhi::ImageView> get_or_create_view(std::shared_ptr<rhi::Image> image,
                                                       const rhi::ImageViewDesc& desc);
    void                            clear();

    std::size_t cached_image_count() const noexcept { return free_images_.size(); }
    std::size_t cached_buffer_count() const noexcept { return free_buffers_.size(); }
    std::size_t total_created_images() const noexcept { return total_created_images_; }
    std::size_t total_created_buffers() const noexcept { return total_created_buffers_; }

private:
    struct PooledImage {
        rhi::ImageDesc              key;
        std::shared_ptr<rhi::Image> image;
        std::uint64_t               last_used_frame = 0;
    };

    struct PooledBuffer {
        rhi::BufferDesc              key;
        std::shared_ptr<rhi::Buffer> buffer;
        std::uint64_t                last_used_frame = 0;
    };

    struct ViewBucket {
        std::vector<std::pair<rhi::ImageViewDesc, std::shared_ptr<rhi::ImageView>>> views;
        std::uint64_t last_used_frame = 0;
    };

    rhi::Device&                                      device_;
    std::uint64_t                                     unused_ttl_frames_ = kDefaultUnusedTTL;
    std::uint64_t                                     current_frame_     = 0;
    std::vector<PooledImage>                          free_images_;
    std::vector<PooledBuffer>                         free_buffers_;
    std::unordered_map<const rhi::Image*, ViewBucket> view_cache_;
    std::size_t                                       total_created_images_  = 0;
    std::size_t                                       total_created_buffers_ = 0;
};

} // namespace vulchovy::render::fg
