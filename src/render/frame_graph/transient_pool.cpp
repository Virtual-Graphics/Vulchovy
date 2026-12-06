#include "render/frame_graph/transient_pool.h"

#include "rhi/device.h"

#include <algorithm>
#include <stdexcept>
#include <unordered_map>
#include <utility>
#include <vector>

namespace vulchovy::render::fg {
namespace {

rhi::ImageDesc normalize_image_desc(rhi::ImageDesc desc) {
    desc.debug_name.clear();
    return desc;
}

rhi::ImageViewDesc normalize_view_desc(rhi::ImageViewDesc desc) {
    desc.debug_name.clear();
    return desc;
}

} // namespace

struct TransientPool::Impl {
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

    struct CachedView {
        rhi::ImageViewDesc              key;
        std::shared_ptr<rhi::ImageView> view;
    };

    struct ViewBucket {
        std::vector<CachedView> views;
        std::uint64_t           last_used_frame = 0;
    };

    std::uint64_t unused_ttl_frames = kDefaultUnusedTTL;
    std::uint64_t current_frame     = 0;

    std::vector<PooledImage>                          free_images;
    std::vector<PooledBuffer>                         free_buffers;
    std::unordered_map<const rhi::Image*, ViewBucket> view_cache;

    std::size_t total_created_images  = 0;
    std::size_t total_created_buffers = 0;
};

TransientPool::TransientPool(rhi::Device& device, std::uint64_t unused_ttl_frames)
    : device_(device), impl_(std::make_unique<Impl>()) {
    impl_->unused_ttl_frames = unused_ttl_frames;
}

TransientPool::~TransientPool() { clear(); }

void TransientPool::begin_frame(std::uint64_t frame_index, DeferReleaseFn defer_release) {
    impl_->current_frame = frame_index;

    const auto is_expired = [&](std::uint64_t last_used) noexcept {
        return frame_index > last_used && (frame_index - last_used) > impl_->unused_ttl_frames;
    };

    auto release_obj = [&](std::shared_ptr<const void> obj) {
        if (!obj) return;
        if (defer_release) {
            defer_release(std::move(obj));
        }
    };

    for (auto it = impl_->view_cache.begin(); it != impl_->view_cache.end();) {
        if (is_expired(it->second.last_used_frame)) {
            for (auto& entry : it->second.views) {
                release_obj(std::move(entry.view));
            }
            it = impl_->view_cache.erase(it);
        } else {
            ++it;
        }
    }

    auto img_it = std::remove_if(impl_->free_images.begin(), impl_->free_images.end(), [&](Impl::PooledImage& entry) {
        if (!is_expired(entry.last_used_frame)) return false;
        if (auto vit = impl_->view_cache.find(entry.image.get()); vit != impl_->view_cache.end()) {
            for (auto& view_entry : vit->second.views) {
                release_obj(std::move(view_entry.view));
            }
            impl_->view_cache.erase(vit);
        }
        release_obj(std::move(entry.image));
        return true;
    });
    impl_->free_images.erase(img_it, impl_->free_images.end());

    auto buf_it = std::remove_if(impl_->free_buffers.begin(), impl_->free_buffers.end(), [&](Impl::PooledBuffer& entry) {
        if (!is_expired(entry.last_used_frame)) return false;
        release_obj(std::move(entry.buffer));
        return true;
    });
    impl_->free_buffers.erase(buf_it, impl_->free_buffers.end());
}

TransientPool::AcquiredImage TransientPool::acquire_image(const rhi::ImageDesc& desc) {
    const auto key = normalize_image_desc(desc);
    for (auto it = impl_->free_images.begin(); it != impl_->free_images.end(); ++it) {
        if (it->key == key) {
            auto image = std::move(it->image);
            impl_->free_images.erase(it);
            return { std::move(image), true };
        }
    }

    auto image = device_.create_image(desc);
    ++impl_->total_created_images;
    return { std::move(image), false };
}

void TransientPool::release_image(std::shared_ptr<rhi::Image> image) {
    if (!image) return;
    auto key = normalize_image_desc(image->desc());
    impl_->free_images.push_back(Impl::PooledImage{
        .key             = std::move(key),
        .image           = std::move(image),
        .last_used_frame = impl_->current_frame,
    });
}

TransientPool::AcquiredBuffer TransientPool::acquire_buffer(const rhi::BufferDesc& desc) {
    for (auto it = impl_->free_buffers.begin(); it != impl_->free_buffers.end(); ++it) {
        if (it->key == desc) {
            auto buffer = std::move(it->buffer);
            impl_->free_buffers.erase(it);
            return { std::move(buffer), true };
        }
    }

    auto buffer = device_.create_buffer(desc);
    ++impl_->total_created_buffers;
    return { std::move(buffer), false };
}

void TransientPool::release_buffer(std::shared_ptr<rhi::Buffer> buffer) {
    if (!buffer) return;
    const auto key = buffer->desc();
    impl_->free_buffers.push_back(Impl::PooledBuffer{
        .key             = key,
        .buffer          = std::move(buffer),
        .last_used_frame = impl_->current_frame,
    });
}

void TransientPool::forget_views(const rhi::Image* image) {
    if (!image) return;
    impl_->view_cache.erase(image);
}

std::shared_ptr<rhi::ImageView> TransientPool::get_or_create_view(std::shared_ptr<rhi::Image> image,
                                                                  const rhi::ImageViewDesc& desc) {
    if (!image) throw std::invalid_argument("Cannot create an image view for a null image");

    auto& bucket           = impl_->view_cache[image.get()];
    bucket.last_used_frame = impl_->current_frame;

    const auto key = normalize_view_desc(desc);
    for (const auto& entry : bucket.views) {
        if (entry.key == key) return entry.view;
    }

    auto view = device_.create_image_view(std::move(image), desc);
    bucket.views.push_back(Impl::CachedView{ .key = key, .view = view });
    return view;
}

void TransientPool::clear() {
    impl_->view_cache.clear();
    impl_->free_images.clear();
    impl_->free_buffers.clear();
}

std::size_t TransientPool::cached_image_count() const noexcept { return impl_->free_images.size(); }
std::size_t TransientPool::cached_buffer_count() const noexcept { return impl_->free_buffers.size(); }
std::size_t TransientPool::total_created_images() const noexcept { return impl_->total_created_images; }
std::size_t TransientPool::total_created_buffers() const noexcept { return impl_->total_created_buffers; }

} // namespace vulchovy::render::fg
