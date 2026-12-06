#include "render/renderer.h"

#include "rhi/device.h"
#include "rhi/log.h"
#include "render/frame/frame_manager.h"
#include "render/pipeline/pipeline.h"
#include "render/render_context.h"
#include "render/resources/resource_manager.h"

#include <stdexcept>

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
    void           begin_frame();
    void           end_frame();
    void           abort_frame();
    void           render(const RenderData& data, const RenderAttachments* attachments,
                          std::uint32_t width, std::uint32_t height);

private:
    rhi::Device&    device_;
    ResourceManager resources_;
    Pipeline        pipeline_;
    // 声明在最后，因此最先析构：先等待 in-flight 帧完成，再释放 Pipeline 和资源。
    FrameManager    frames_;
    bool            frame_failed_ = false;
};

Renderer::Impl::Impl(rhi::Device& device)
    : device_(device), resources_(device), pipeline_(device, resources_), frames_(device)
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

void Renderer::Impl::begin_frame() {
    frames_.begin_frame();
    frame_failed_ = false;
}

void Renderer::Impl::end_frame() {
    if (frames_.in_frame() && frame_failed_) {
        throw std::logic_error("The current frame failed to record; call abort_frame()");
    }
    frames_.end_frame();
}

void Renderer::Impl::abort_frame() {
    frames_.abort_frame();
    frame_failed_ = false;
}

void Renderer::Impl::render(const RenderData& data, const RenderAttachments* attachments,
                            std::uint32_t width, std::uint32_t height)
{
    if (!frames_.in_frame()) throw std::logic_error("render() requires an active frame");
    if (frame_failed_) throw std::logic_error("The current frame failed to record; call abort_frame()");
    if (!attachments && (width == 0 || height == 0)) return;

    // 解析失败发生在录制之前，当前帧不受影响。
    pipeline_.prepare(data);
    RenderContext ctx(device_, frames_.current_frame());
    try {
        pipeline_.record(ctx, data, attachments, width, height);
    } catch (...) {
        frame_failed_ = true;
        throw;
    }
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

void Renderer::begin_frame() { impl_->begin_frame(); }
void Renderer::end_frame()   { impl_->end_frame(); }
void Renderer::abort_frame() { impl_->abort_frame(); }

void Renderer::render(const RenderData& data, std::uint32_t width, std::uint32_t height) {
    impl_->render(data, nullptr, width, height);
}

void Renderer::render(const RenderData& data, const RenderAttachments& attachments) {
    impl_->render(data, &attachments, attachments.width, attachments.height);
}

} // namespace vulchovy::render
