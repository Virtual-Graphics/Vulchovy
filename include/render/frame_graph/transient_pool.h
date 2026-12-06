#pragma once

#include "rhi/buffer.h"
#include "rhi/image.h"
#include "rhi/image_view.h"

#include <cstdint>
#include <functional>
#include <memory>

namespace vulchovy::rhi {
class Device;
} // namespace vulchovy::rhi

namespace vulchovy::render::fg {

// Cross-frame transient resource pool & ImageView cache.
// Supports:
//  - Intra-frame object-level aliasing for non-overlapping resource lifetimes
//  - Cross-frame descriptor pooling with TTL eviction via defer_release
//  - Ownership detachment for FrameGraph::export_image()
//  - Cached (Image*, ImageViewDesc) -> ImageView lookup
class TransientPool {
public:
    using DeferReleaseFn = std::function<void(std::shared_ptr<const void>)>;

    static constexpr std::uint64_t kDefaultUnusedTTL = 4;

    explicit TransientPool(rhi::Device& device, std::uint64_t unused_ttl_frames = kDefaultUnusedTTL);
    ~TransientPool();

    TransientPool(const TransientPool&)            = delete;
    TransientPool& operator=(const TransientPool&) = delete;

    rhi::Device& device() noexcept { return device_; }

    // Advances frame counter and evicts resources unused for more than unused_ttl_frames.
    // Pass Frame::defer_release so evicted GPU objects survive until in-flight GPU work completes.
    void begin_frame(std::uint64_t frame_index, DeferReleaseFn defer_release = {});

    // Acquires a pooled image matching desc (ignoring debug_name), or creates a new one.
    // Returns {image, reused_from_pool}.
    struct AcquiredImage {
        std::shared_ptr<rhi::Image> image;
        bool                        from_pool = false;
    };
    AcquiredImage acquire_image(const rhi::ImageDesc& desc);
    void release_image(std::shared_ptr<rhi::Image> image);

    struct AcquiredBuffer {
        std::shared_ptr<rhi::Buffer> buffer;
        bool                         from_pool = false;
    };
    AcquiredBuffer acquire_buffer(const rhi::BufferDesc& desc);
    void release_buffer(std::shared_ptr<rhi::Buffer> buffer);

    // Removes cached views for an image that is being exported or destroyed externally.
    void forget_views(const rhi::Image* image);

    // Returns a cached ImageView for (image, desc), creating one on cache miss.
    std::shared_ptr<rhi::ImageView> get_or_create_view(std::shared_ptr<rhi::Image> image,
                                                       const rhi::ImageViewDesc& desc);

    // Releases all pooled resources immediately (used at shutdown or after GPU idle).
    void clear();

    // Diagnostic statistics (useful for profiling and unit tests).
    std::size_t cached_image_count() const noexcept;
    std::size_t cached_buffer_count() const noexcept;
    std::size_t total_created_images() const noexcept;
    std::size_t total_created_buffers() const noexcept;

private:
    struct Impl;
    rhi::Device&          device_;
    std::unique_ptr<Impl> impl_;
};

} // namespace vulchovy::render::fg
