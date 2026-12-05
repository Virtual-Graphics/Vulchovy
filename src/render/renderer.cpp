#include "render/renderer.h"

#include "rhi/device.h"
#include "rhi/log.h"
#include "rhi/opengl/debug.h"
#include "render/pipeline/pipeline.h"
#include "render/resources/resource_manager.h"

namespace vulchovy::render {

struct Renderer::Impl final {
    explicit Impl(rhi::Device& device);
    ~Impl();

    MeshHandle     create_mesh(const MeshData& data);
    void           destroy_mesh(MeshHandle mesh);
    MaterialHandle create_material(const Material& material);
    void           update_material(MaterialHandle handle, const Material& material);
    void           destroy_material(MaterialHandle material);
    TextureHandle  create_texture(const TextureData& texture);
    void           destroy_texture(TextureHandle texture);
    void           render(const RenderData& data, const RenderAttachments* attachments,
                          std::uint32_t width, std::uint32_t height);

private:
    ResourceManager resources_;
    Pipeline        pipeline_;
};

Renderer::Impl::Impl(rhi::Device& device)
    : resources_(device), pipeline_(device, resources_)
{
    rhi::log::debug("Renderer: initialized");
}

Renderer::Impl::~Impl() { rhi::log::debug("Renderer: shutting down"); }

MeshHandle     Renderer::Impl::create_mesh(const MeshData& data)                        { return resources_.create_mesh(data); }
void           Renderer::Impl::destroy_mesh(MeshHandle mesh)                            { resources_.destroy_mesh(mesh); }
MaterialHandle Renderer::Impl::create_material(const Material& material)                { return resources_.create_material(material); }
void           Renderer::Impl::update_material(MaterialHandle h, const Material& mat)   { resources_.update_material(h, mat); }
void           Renderer::Impl::destroy_material(MaterialHandle material)                { resources_.destroy_material(material); }
TextureHandle  Renderer::Impl::create_texture(const TextureData& texture)               { return resources_.create_texture(texture); }
void           Renderer::Impl::destroy_texture(TextureHandle texture)                   { resources_.destroy_texture(texture); }

void Renderer::Impl::render(const RenderData& data, const RenderAttachments* attachments,
                            std::uint32_t width, std::uint32_t height)
{
    pipeline_.render(data, attachments, width, height);
}

// --- Public API ---------------------------------------------------------

Renderer::Renderer(rhi::Device& device) : impl_(std::make_unique<Impl>(device)) {}
Renderer::~Renderer() = default;

MeshHandle     Renderer::create_mesh(const MeshData& data)                        { return impl_->create_mesh(data); }
void           Renderer::destroy_mesh(MeshHandle mesh)                            { impl_->destroy_mesh(mesh); }
MaterialHandle Renderer::create_material(const Material& material)                { return impl_->create_material(material); }
void           Renderer::update_material(MaterialHandle h, const Material& mat)   { impl_->update_material(h, mat); }
void           Renderer::destroy_material(MaterialHandle h)                       { impl_->destroy_material(h); }
TextureHandle  Renderer::create_texture(const TextureData& texture)               { return impl_->create_texture(texture); }
void           Renderer::destroy_texture(TextureHandle h)                         { impl_->destroy_texture(h); }

void Renderer::render(const RenderData& data, std::uint32_t width, std::uint32_t height) {
    if (width == 0 || height == 0) return;
    impl_->render(data, nullptr, width, height);
}

void Renderer::render(const RenderData& data, const RenderAttachments& attachments) {
    impl_->render(data, &attachments, attachments.width, attachments.height);
}

} // namespace vulchovy::render
