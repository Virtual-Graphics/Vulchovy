#include "render/frame_graph/transient_pool.h"

#include "rhi/device.h"
#include "rhi/log.h"

#include <algorithm>
#include <stdexcept>
#include <utility>

namespace vulchovy::render::fg {
namespace {

rhi::ImageDesc normalize(rhi::ImageDesc desc) {
    desc.debug_name.clear();
    return desc;
}

rhi::ImageViewDesc normalize(rhi::ImageViewDesc desc) {
    desc.debug_name.clear();
    return desc;
}

} // namespace

void TransientPool::begin_frame(std::uint64_t frame_index, DeferReleaseFn defer_release) {
    current_frame_ = frame_index;
    const auto expired = [&](std::uint64_t last_used) noexcept {
        return frame_index > last_used && (frame_index - last_used) > unused_ttl_frames_;
    };
    const auto release = [&](std::shared_ptr<const void> obj) {
        if (obj && defer_release) defer_release(std::move(obj));
    };

    std::size_t evicted_views   = 0;
    std::size_t evicted_images  = 0;
    std::size_t evicted_buffers = 0;

    for (auto it = view_cache_.begin(); it != view_cache_.end();) {
        if (expired(it->second.last_used_frame)) {
            for (auto& [_, view] : it->second.views) release(std::move(view));
            it = view_cache_.erase(it);
            ++evicted_views;
        } else {
            ++it;
        }
    }

    std::erase_if(free_images_, [&](PooledImage& entry) {
        if (!expired(entry.last_used_frame)) return false;
        if (auto vit = view_cache_.find(entry.image.get()); vit != view_cache_.end()) {
            for (auto& [_, view] : vit->second.views) release(std::move(view));
            view_cache_.erase(vit);
        }
        release(std::move(entry.image));
        ++evicted_images;
        return true;
    });

    std::erase_if(free_buffers_, [&](PooledBuffer& entry) {
        if (!expired(entry.last_used_frame)) return false;
        release(std::move(entry.buffer));
        ++evicted_buffers;
        return true;
    });

    if (evicted_images > 0 || evicted_buffers > 0 || evicted_views > 0) {
        rhi::log::debug("[Frame Graph][Pool]\tEvicted {} images, {} buffers, {} view buckets (frame {})",
                        evicted_images, evicted_buffers, evicted_views, frame_index);
    }
}

std::shared_ptr<rhi::Image> TransientPool::acquire_image(const rhi::ImageDesc& desc) {
    const auto key = normalize(desc);
    for (auto it = free_images_.begin(); it != free_images_.end(); ++it) {
        if (it->key == key) {
            auto img = std::move(it->image);
            free_images_.erase(it);
            rhi::log::trace("[Frame Graph][Pool]\tReused image '{}' ({}x{})",
                            desc.debug_name, desc.extent.width, desc.extent.height);
            return img;
        }
    }
    ++total_created_images_;
    rhi::log::debug("[Frame Graph][Pool]\tCreated image '{}' ({}x{}, mips={}, layers={})",
                    desc.debug_name, desc.extent.width, desc.extent.height, desc.mip_levels, desc.array_layers);
    return device_.create_image(desc);
}

void TransientPool::release_image(std::shared_ptr<rhi::Image> image) {
    if (!image) return;
    auto key = normalize(image->desc());
    free_images_.push_back({ std::move(key), std::move(image), current_frame_ });
}

std::shared_ptr<rhi::Buffer> TransientPool::acquire_buffer(const rhi::BufferDesc& desc) {
    for (auto it = free_buffers_.begin(); it != free_buffers_.end(); ++it) {
        if (it->key == desc) {
            auto buf = std::move(it->buffer);
            free_buffers_.erase(it);
            rhi::log::trace("[Frame Graph][Pool]\tReused buffer ({} bytes)", desc.size_bytes);
            return buf;
        }
    }
    ++total_created_buffers_;
    rhi::log::debug("[Frame Graph][Pool]\tCreated buffer ({} bytes)", desc.size_bytes);
    return device_.create_buffer(desc);
}

void TransientPool::release_buffer(std::shared_ptr<rhi::Buffer> buffer) {
    if (!buffer) return;
    const auto key = buffer->desc();
    free_buffers_.push_back({ key, std::move(buffer), current_frame_ });
}

std::shared_ptr<rhi::ImageView> TransientPool::get_or_create_view(std::shared_ptr<rhi::Image> image,
                                                                  const rhi::ImageViewDesc& desc) {
    if (!image) throw std::invalid_argument("Cannot create an image view for a null image");
    auto& bucket           = view_cache_[image.get()];
    bucket.last_used_frame = current_frame_;

    const auto key = normalize(desc);
    for (const auto& [cached_key, view] : bucket.views) {
        if (cached_key == key) return view;
    }
    auto view = device_.create_image_view(std::move(image), desc);
    bucket.views.emplace_back(key, view);
    return view;
}

void TransientPool::clear() {
    view_cache_.clear();
    free_images_.clear();
    free_buffers_.clear();
}

} // namespace vulchovy::render::fg
