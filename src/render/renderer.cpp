#include "render/renderer.h"

#include "render/frame/frame_manager.h"
#include "render/passes/forward_pass.h"
#include "render/passes/pick_pass.h"
#include "render/passes/shadow_pass.h"
#include "render/passes/sprite_pass.h"
#include "render/render_context.h"
#include "render/resources/resource_manager.h"
#include "render/resources/texture.h"
#include "rhi/device.h"
#include "rhi/log.h"

#include <algorithm>
#include <stdexcept>
#include <utility>

namespace vulchovy::render {
namespace {

std::shared_ptr<const ResolvedScene> resolve_scene(const ResourceManager& resources, const RenderData& data) {
    auto resolved  = std::make_shared<ResolvedScene>();
    resolved->data = data;

    resolved->meshes.reserve(data.meshes_.size());
    for (const auto& m : data.meshes_) {
        const auto* mesh = resources.find_mesh(m.mesh_);
        const auto* mat  = resources.find_material(m.material_);
        if (!mesh || !mat) {
            rhi::log::error("Render item references an invalid resource (mesh: {}, material: {})",
                            m.mesh_.value_, m.material_.value_);
            throw std::invalid_argument("Render item references an invalid resource");
        }
        resolved->meshes.push_back({ 
            mesh, 
            mat, 
            m.world_transform_, 
            m.entity_id_ 
        });
    }

    resolved->sprites.reserve(data.sprites_.size());
    for (const auto& s : data.sprites_) {
        const Texture* tex = nullptr;
        if (s.texture_.value_ != 0) {
            tex = resources.find_texture(s.texture_);
            if (!tex) {
                rhi::log::error("Sprite references an invalid texture: {}", s.texture_.value_);
                throw std::invalid_argument("Sprite references an invalid texture");
            }
        }
        resolved->sprites.push_back({
            tex,
            s.color_, s.uv_rect_, s.pivot_,
            { s.flip_x_ ? 1.0f : 0.0f, s.flip_y_ ? 1.0f : 0.0f },
            s.sorting_order_,
            s.world_transform_,
            s.entity_id_,
        });
    }

    // Sprites sorted by sorting_order (stable preserves scene order for equal keys).
    std::stable_sort(resolved->sprites.begin(), resolved->sprites.end(),
        [](const SpriteDraw& a, const SpriteDraw& b) {
            return a.sorting_order < b.sorting_order;
        });

    return resolved;
}

} // namespace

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
                          std::uint32_t width, std::uint32_t height, const RenderHooks& hooks);
    void           execute_graph(const std::function<void(fg::FrameGraph&, fg::Blackboard&)>& build_fn);
    void           add_scene_passes(fg::FrameGraph& graph, fg::Blackboard& blackboard, const RenderData& data);
    void           add_pick_passes(fg::FrameGraph& graph, fg::Blackboard& blackboard, const RenderData& data,
                                   const PickRequest& request);
    std::uint32_t  wait_and_read_pick_id();

private:
    rhi::Device&      device_;
    ResourceManager   resources_;
    ShadowPass        shadow_pass_;
    ForwardPass       forward_pass_;
    SpritePass        sprite_pass_;
    PickPass          pick_pass_;
    fg::TransientPool transient_pool_;
    fg::FrameGraph    frame_graph_;
    fg::Blackboard    blackboard_;
    // 声明在最后，因此最先析构：先等待 in-flight 帧完成，再释放 FrameGraph、TransientPool、各 Pass 和资源。
    FrameManager      frames_;
    bool              frame_failed_ = false;
};

Renderer::Impl::Impl(rhi::Device& device)
    : device_(device),
      resources_(device),
      shadow_pass_(device),
      forward_pass_(device),
      sprite_pass_(device),
      pick_pass_(device),
      transient_pool_(device),
      frame_graph_(transient_pool_),
      frames_(device) {
    rhi::log::debug("Renderer: initialized (Frame Graph)");
}

Renderer::Impl::~Impl() { rhi::log::debug("Renderer: shutting down"); }

MeshHandle     Renderer::Impl::create_mesh(const MeshData& data)                      { return resources_.create_mesh(data); }
void           Renderer::Impl::destroy_mesh(MeshHandle mesh)                          { resources_.destroy_mesh(mesh); }
MaterialHandle Renderer::Impl::create_material(const Material& material)              { return resources_.create_material(material); }
void           Renderer::Impl::update_material(MaterialHandle h, const Material& mat) { resources_.update_material(h, mat); }
void           Renderer::Impl::destroy_material(MaterialHandle material)              { resources_.destroy_material(material); }
TextureHandle  Renderer::Impl::create_texture(const TextureData& texture)             { return resources_.create_texture(texture); }
void           Renderer::Impl::destroy_texture(TextureHandle texture)                 { resources_.destroy_texture(texture); }

void Renderer::Impl::begin_frame() {
    auto& frame   = frames_.begin_frame();
    frame_failed_ = false;
    transient_pool_.begin_frame(frames_.frame_index(),
        [&frame](std::shared_ptr<const void> obj) { frame.defer_release(std::move(obj)); });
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

void Renderer::Impl::add_scene_passes(fg::FrameGraph& graph, fg::Blackboard& blackboard, const RenderData& data) {
    // Handle resolution & validation happens before recording; invalid handles leave the command buffer untouched.
    auto resolved = resolve_scene(resources_, data);
    shadow_pass_.add_to_graph(graph, blackboard, resolved);
    forward_pass_.add_to_graph(graph, blackboard, resolved);
    sprite_pass_.add_to_graph(graph, blackboard, resolved);
}

void Renderer::Impl::add_pick_passes(fg::FrameGraph& graph, fg::Blackboard& blackboard, const RenderData& data,
                                     const PickRequest& request) {
    auto resolved = resolve_scene(resources_, data);
    pick_pass_.add_to_graph(graph, blackboard, resolved, request);
}

std::uint32_t Renderer::Impl::wait_and_read_pick_id() {
    frames_.wait_idle();
    return pick_pass_.read_result();
}

void Renderer::Impl::execute_graph(const std::function<void(fg::FrameGraph&, fg::Blackboard&)>& build_fn) {
    if (!frames_.in_frame()) throw std::logic_error("render() requires an active frame");
    if (frame_failed_) throw std::logic_error("The current frame failed to record; call abort_frame()");
    if (!build_fn) return;

    frame_graph_.reset();
    blackboard_.clear();

    // Setup + compile happen before touching the command buffer, preserving exception safety.
    build_fn(frame_graph_, blackboard_);
    frame_graph_.compile();

    RenderContext ctx(device_, frames_.current_frame());
    try {
        frame_graph_.execute(ctx);
    } catch (...) {
        frame_failed_ = true;
        throw;
    }
}

void Renderer::Impl::render(const RenderData& data, const RenderAttachments* attachments,
                            std::uint32_t width, std::uint32_t height, const RenderHooks& hooks) {
    if (!frames_.in_frame()) throw std::logic_error("render() requires an active frame");
    if (frame_failed_) throw std::logic_error("The current frame failed to record; call abort_frame()");
    if (!attachments && (width == 0 || height == 0)) return;

    execute_graph([&](fg::FrameGraph& fg, fg::Blackboard& bb) {
        if (attachments) {
            bb.add<MainTargetData>(import_render_attachments(fg, "MainTarget", *attachments));
        } else {
            bb.add<MainTargetData>(import_backbuffer_target(fg, "Backbuffer", width, height));
        }
        add_scene_passes(fg, bb, data);
        if (hooks.after_scene) {
            hooks.after_scene(fg, bb);
        }
    });
}

// --- Public API ---------------------------------------------------------

Renderer::Renderer(rhi::Device& device) : impl_(std::make_unique<Impl>(device)) {}
Renderer::~Renderer() = default;

MeshHandle     Renderer::create_mesh(const MeshData& data)                      { return impl_->create_mesh(data); }
void           Renderer::destroy_mesh(MeshHandle mesh)                          { impl_->destroy_mesh(mesh); }
MaterialHandle Renderer::create_material(const Material& material)              { return impl_->create_material(material); }
void           Renderer::update_material(MaterialHandle h, const Material& mat) { impl_->update_material(h, mat); }
void           Renderer::destroy_material(MaterialHandle h)                     { impl_->destroy_material(h); }
TextureHandle  Renderer::create_texture(const TextureData& texture)             { return impl_->create_texture(texture); }
void           Renderer::destroy_texture(TextureHandle h)                       { impl_->destroy_texture(h); }

void Renderer::begin_frame() { impl_->begin_frame(); }
void Renderer::end_frame()   { impl_->end_frame(); }
void Renderer::abort_frame() { impl_->abort_frame(); }

void Renderer::render(const RenderData& data, std::uint32_t width, std::uint32_t height, const RenderHooks& hooks) {
    impl_->render(data, nullptr, width, height, hooks);
}

void Renderer::render(const RenderData& data, const RenderAttachments& attachments, const RenderHooks& hooks) {
    impl_->render(data, &attachments, attachments.width, attachments.height, hooks);
}

void Renderer::execute_graph(const std::function<void(fg::FrameGraph&, fg::Blackboard&)>& build_fn) {
    impl_->execute_graph(build_fn);
}

void Renderer::add_scene_passes(fg::FrameGraph& graph, fg::Blackboard& blackboard, const RenderData& data) {
    impl_->add_scene_passes(graph, blackboard, data);
}

void Renderer::add_pick_passes(fg::FrameGraph& graph, fg::Blackboard& blackboard, const RenderData& data,
                               const PickRequest& request) {
    impl_->add_pick_passes(graph, blackboard, data, request);
}

std::uint32_t Renderer::wait_and_read_pick_id() {
    return impl_->wait_and_read_pick_id();
}

} // namespace vulchovy::render
