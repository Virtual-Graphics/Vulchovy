#include "render/renderer.h"

#include "rhi/device.h"
#include "rhi/log.h"
#include "rhi/opengl/debug.h"
#include "rhi/opengl/render_target.h"
#include "render/pipeline/pipeline.h"
#include "render/resources/resource_manager.h"

#include <algorithm>
#include <stdexcept>

namespace vulchovy::render {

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
    ResourceManager resources_;
    Pipeline pipeline_;
};

Renderer::Impl::Impl(const rhi::Device& device, const rhi::LogSink& log)
        : device_(device), log_(log), resources_(log) {
    ::vulchovy::rhi::detail::log(::vulchovy::rhi::LogLevel::Debug, "Renderer: initialized");
}

Renderer::Impl::~Impl() {
    rhi::detail::LogScope log_scope(&log_);
    ::vulchovy::rhi::detail::log(::vulchovy::rhi::LogLevel::Debug, "Renderer: shutting down");
}

MeshHandle Renderer::Impl::create_mesh(const MeshData& data) { return resources_.create_mesh(data); }
void Renderer::Impl::destroy_mesh(MeshHandle mesh) { resources_.destroy_mesh(mesh); }
MaterialHandle Renderer::Impl::create_material(const Material& material) { return resources_.create_material(material); }
void Renderer::Impl::update_material(MaterialHandle handle, const Material& material) { resources_.update_material(handle, material); }
void Renderer::Impl::destroy_material(MaterialHandle material) { resources_.destroy_material(material); }
TextureHandle Renderer::Impl::create_texture(const TextureData& texture) { return resources_.create_texture(texture); }
void Renderer::Impl::destroy_texture(TextureHandle texture) { resources_.destroy_texture(texture); }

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
                texture = resources_.find_texture(item.sprite_.texture_);
                if (!texture) {
                    ::vulchovy::rhi::detail::log(::vulchovy::rhi::LogLevel::Error, "Sprite render item references an invalid texture: {}",
                                                 item.sprite_.texture_.value_);
                    throw std::invalid_argument("Sprite render item references an invalid texture");
                }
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

        const auto* mesh     = resources_.find_mesh(item.mesh_);
        const auto* material = resources_.find_material(item.material_);
        if (!mesh || !material) {
            ::vulchovy::rhi::detail::log(::vulchovy::rhi::LogLevel::Error, "Render item references an invalid resource (mesh: {}, material: {})",
                                         item.mesh_.value_, item.material_.value_);
            throw std::invalid_argument("Render item references an invalid resource");
        }
        items.push_back(DrawItem{ .kind_            = RenderItemKind::Mesh,
                                  .world_transform_ = item.world_transform_,
                                  .mesh_            = mesh,
                                  .material_        = material });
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
