#include "render/renderer.h"

#include "rhi/device.h"
#include "rhi/log.h"
#include "rhi/opengl/debug.h"
#include "rhi/opengl/render_target.h"
#include "rhi/opengl/texture.h"
#include "render/resources/mesh_gpu.h"
#include "render/pipeline/pipeline.h"
#include "render/resources/material.h"

#include <algorithm>
#include <atomic>
#include <cstdint>
#include <limits>
#include <stdexcept>
#include <unordered_map>
#include <utility>

namespace vulchovy::render {
namespace {

std::uint64_t next_resource_id() {
    static std::atomic_uint64_t next{ 1 };
    return next.fetch_add(1, std::memory_order_relaxed);
}

} // namespace

struct Renderer::Impl final {
    Impl(const rhi::Device& device, const rhi::LogSink& log);
    ~Impl();

    MeshHandle create_mesh(const MeshData& data);
    void destroy_mesh(MeshHandle mesh);
    MaterialHandle create_material(const Material& material);
    void update_material(MaterialHandle handle, const Material& material);
    void destroy_material(MaterialHandle material);
    TextureHandle create_texture(const TextureData& texture);
    void destroy_texture(TextureHandle texture);
    void render(const RenderData& data, rhi::RenderTarget* target);

private:
    const rhi::Device& device_;
    const rhi::LogSink& log_;
    std::unordered_map<std::uint64_t, std::unique_ptr<MeshGPU>> meshes_;
    std::unordered_map<std::uint64_t, Material> materials_;
    std::unordered_map<std::uint64_t, std::unique_ptr<rhi::gl::Texture>> textures_;
    Pipeline pipeline_;
};

Renderer::Impl::Impl(const rhi::Device& device, const rhi::LogSink& log)
        : device_(device), log_(log) {
    ::vulchovy::rhi::detail::log(::vulchovy::rhi::LogLevel::Debug, "Renderer: initialized");
}

Renderer::Impl::~Impl() {
    rhi::detail::LogScope log_scope(&log_);
    ::vulchovy::rhi::detail::log(::vulchovy::rhi::LogLevel::Debug, "Renderer: shutting down ({} meshes, {} materials, {} textures remaining)",
                                 meshes_.size(), materials_.size(), textures_.size());
}

MeshHandle Renderer::Impl::create_mesh(const MeshData& data) {
    rhi::detail::LogScope log_scope(&log_);
    auto mesh = std::make_unique<MeshGPU>(data);
    MeshHandle handle{ next_resource_id() };
    meshes_.emplace(handle.value_, std::move(mesh));
    ::vulchovy::rhi::detail::log(::vulchovy::rhi::LogLevel::Debug, "Created mesh {} ({} vertices, {} indices)", handle.value_, data.vertices_.size(),
                                 data.indices_.size());
    return handle;
}

void Renderer::Impl::destroy_mesh(MeshHandle mesh) {
    rhi::detail::LogScope log_scope(&log_);
    if (meshes_.erase(mesh.value_) == 0) {
        ::vulchovy::rhi::detail::log(::vulchovy::rhi::LogLevel::Error, "Invalid mesh handle: {}", mesh.value_);
        throw std::invalid_argument("Invalid mesh handle");
    }
    ::vulchovy::rhi::detail::log(::vulchovy::rhi::LogLevel::Debug, "Destroyed mesh {}", mesh.value_);
}

MaterialHandle Renderer::Impl::create_material(const Material& material) {
    rhi::detail::LogScope log_scope(&log_);
    MaterialHandle handle{ next_resource_id() };
    materials_.emplace(handle.value_, material);
    ::vulchovy::rhi::detail::log(::vulchovy::rhi::LogLevel::Debug, "Created material {}", handle.value_);
    return handle;
}

void Renderer::Impl::update_material(MaterialHandle handle, const Material& material) {
    rhi::detail::LogScope log_scope(&log_);
    auto it = materials_.find(handle.value_);
    if (it == materials_.end()) {
        ::vulchovy::rhi::detail::log(::vulchovy::rhi::LogLevel::Error, "Invalid material handle: {}", handle.value_);
        throw std::invalid_argument("Invalid material handle");
    }
    it->second = material;
    ::vulchovy::rhi::detail::log(::vulchovy::rhi::LogLevel::Trace, "Updated material {}", handle.value_);
}

void Renderer::Impl::destroy_material(MaterialHandle material) {
    rhi::detail::LogScope log_scope(&log_);
    if (materials_.erase(material.value_) == 0) {
        ::vulchovy::rhi::detail::log(::vulchovy::rhi::LogLevel::Error, "Invalid material handle: {}", material.value_);
        throw std::invalid_argument("Invalid material handle");
    }
    ::vulchovy::rhi::detail::log(::vulchovy::rhi::LogLevel::Debug, "Destroyed material {}", material.value_);
}

TextureHandle Renderer::Impl::create_texture(const TextureData& texture) {
    rhi::detail::LogScope log_scope(&log_);
    if (texture.width_ == 0 || texture.height_ == 0) {
        throw std::invalid_argument("Texture dimensions must be non-zero");
    }
    if (texture.format_ != TextureFormat::RGBA8) {
        throw std::invalid_argument("Unsupported texture format");
    }

    constexpr auto max     = std::numeric_limits<std::uint64_t>::max();
    const auto pixel_count = static_cast<std::uint64_t>(texture.width_) * static_cast<std::uint64_t>(texture.height_);
    if (pixel_count > max / 4) {
        throw std::invalid_argument("Texture is too large");
    }
    const std::uint64_t expected = pixel_count * 4;
    if (texture.pixels_.size() != expected) {
        throw std::invalid_argument("Texture pixel data has an invalid size");
    }

    rhi::gl::Image image(rhi::gl::Image::Format::RGBA8, texture.width_, texture.height_, 1);
    image.set_data(texture.pixels_.data());
    rhi::gl::Sampler sampler(rhi::gl::Sampler::Spec::clamp_to_edge());

    TextureHandle handle{ next_resource_id() };
    textures_.emplace(handle.value_, std::make_unique<rhi::gl::Texture>(std::move(image), std::move(sampler)));
    ::vulchovy::rhi::detail::log(::vulchovy::rhi::LogLevel::Debug, "Created texture {} ({}x{})", handle.value_, texture.width_, texture.height_);
    return handle;
}

void Renderer::Impl::destroy_texture(TextureHandle texture) {
    rhi::detail::LogScope log_scope(&log_);
    if (textures_.erase(texture.value_) == 0) {
        ::vulchovy::rhi::detail::log(::vulchovy::rhi::LogLevel::Error, "Invalid texture handle: {}", texture.value_);
        throw std::invalid_argument("Invalid texture handle");
    }
    ::vulchovy::rhi::detail::log(::vulchovy::rhi::LogLevel::Debug, "Destroyed texture {}", texture.value_);
}

void Renderer::Impl::render(const RenderData& data, rhi::RenderTarget* target) {
    rhi::detail::LogScope log_scope(&log_);

    rhi::gl::DebugScope scope("Renderer::render");
    auto* render_target = dynamic_cast<rhi::gl::OpenGLRenderTarget*>(target);
    if (target && (!render_target || render_target->owner() != &device_)) {
        throw std::invalid_argument("Render target belongs to a different device");
    }

    std::vector<DrawItem> items;
    items.reserve(data.items_.size());
    for (const auto& item: data.items_) {
        if (item.kind_ == RenderItemKind::Sprite) {
            const rhi::gl::Texture* texture = nullptr;
            if (item.sprite_.texture_.value_ != 0) {
                const auto found = textures_.find(item.sprite_.texture_.value_);
                if (found == textures_.end()) {
                    ::vulchovy::rhi::detail::log(::vulchovy::rhi::LogLevel::Error, "Sprite render item references an invalid texture: {}",
                                                 item.sprite_.texture_.value_);
                    throw std::invalid_argument("Sprite render item references an invalid texture");
                }
                texture = found->second.get();
            }

            items.push_back(DrawItem{
                .kind_            = RenderItemKind::Sprite,
                .world_transform_ = item.world_transform_,
                .sprite_          = Sprite{ .texture_       = texture,
                                           .color_         = item.sprite_.color_,
                                           .uv_rect_       = item.sprite_.uv_rect_,
                                           .pivot_         = item.sprite_.pivot_,
                                           .flip_x_        = item.sprite_.flip_x_,
                                           .flip_y_        = item.sprite_.flip_y_,
                                           .sorting_order_ = item.sprite_.sorting_order_ }
            });
            continue;
        }

        const auto mesh     = meshes_.find(item.mesh_.value_);
        const auto material = materials_.find(item.material_.value_);
        if (mesh == meshes_.end() || material == materials_.end()) {
            ::vulchovy::rhi::detail::log(::vulchovy::rhi::LogLevel::Error, "Render item references an invalid resource (mesh: {}, material: {})",
                                         item.mesh_.value_, item.material_.value_);
            throw std::invalid_argument("Render item references an invalid resource");
        }
        items.push_back(DrawItem{ .kind_            = RenderItemKind::Mesh,
                                  .world_transform_ = item.world_transform_,
                                  .mesh_            = mesh->second.get(),
                                  .material_        = &material->second });
    }

    std::stable_sort(items.begin(), items.end(), [](const DrawItem& a, const DrawItem& b) {
        const bool a_sprite = a.kind_ == RenderItemKind::Sprite;
        const bool b_sprite = b.kind_ == RenderItemKind::Sprite;
        if (a_sprite != b_sprite) return !a_sprite;
        return a_sprite && a.sprite_.sorting_order_ < b.sprite_.sorting_order_;
    });

    pipeline_.render(data, render_target, items);
}

Renderer::Renderer(rhi::Device& device) : impl_(std::make_unique<Impl>(device, device.log_sink())) {}
Renderer::~Renderer() = default;

MeshHandle Renderer::create_mesh(const MeshData& data) { return impl_->create_mesh(data); }
void Renderer::destroy_mesh(MeshHandle mesh) { impl_->destroy_mesh(mesh); }
MaterialHandle Renderer::create_material(const Material& material) { return impl_->create_material(material); }
void Renderer::update_material(MaterialHandle handle, const Material& material) { impl_->update_material(handle, material); }
void Renderer::destroy_material(MaterialHandle handle) { impl_->destroy_material(handle); }
TextureHandle Renderer::create_texture(const TextureData& texture) { return impl_->create_texture(texture); }
void Renderer::destroy_texture(TextureHandle handle) { impl_->destroy_texture(handle); }
void Renderer::render(const RenderData& data, rhi::RenderTarget* target) { impl_->render(data, target); }

} // namespace vulchovy::render
