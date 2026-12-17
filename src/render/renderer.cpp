#include "render/renderer.h"

#include "render/render_context.h"
#include "render/resources/mesh_gpu.h"
#include "render/resources/texture.h"
#include "rhi/device.h"
#include "rhi/log.h"

#include <algorithm>
#include <glm/gtc/matrix_inverse.hpp>
#include <glm/gtc/matrix_transform.hpp>
#include <stdexcept>
#include <utility>

namespace vulchovy::render {
namespace {

glm::vec3 srgb_to_linear(const glm::vec3& c) noexcept {
    return glm::pow(glm::max(c, glm::vec3(0.0f)), glm::vec3(2.2f));
}

float halton(std::uint64_t index, std::uint32_t base) noexcept {
    float f = 1.0f;
    float r = 0.0f;
    std::uint64_t i = index;
    while (i > 0u) {
        f /= static_cast<float>(base);
        r += f * static_cast<float>(i % base);
        i /= base;
    }
    return r;
}

const Texture* resolve_texture_or_default(const ResourceManager& resources, TextureHandle handle, const Texture& fallback) {
    if (handle.value_ == 0) return &fallback;
    const auto* tex = resources.find_texture(handle);
    if (!tex) {
        rhi::log::error("Material references an invalid texture: {}", handle.value_);
        throw std::invalid_argument("Material references an invalid texture");
    }
    return tex;
}

ResolvedMaterial resolve_material(const ResourceManager& resources, const Material& mat) {
    const auto& white = resources.default_white_texture();
    const auto& flat  = resources.default_flat_normal_texture();
    return ResolvedMaterial{
        .base_color_factor_          = mat.base_color_factor_,
        .metallic_factor_            = mat.metallic_factor_,
        .roughness_factor_           = mat.roughness_factor_,
        .normal_scale_               = mat.normal_scale_,
        .occlusion_strength_         = mat.occlusion_strength_,
        .emissive_factor_            = mat.emissive_factor_,
        .alpha_mode_                 = mat.alpha_mode_,
        .alpha_cutoff_               = mat.alpha_cutoff_,
        .double_sided_               = mat.double_sided_,
        .has_normal_map_             = mat.normal_texture_.value_ != 0,
        .base_color_texture_         = resolve_texture_or_default(resources, mat.base_color_texture_, white),
        .metallic_roughness_texture_ = resolve_texture_or_default(resources, mat.metallic_roughness_texture_, white),
        .normal_texture_             = resolve_texture_or_default(resources, mat.normal_texture_, flat),
        .occlusion_texture_          = resolve_texture_or_default(resources, mat.occlusion_texture_, white),
        .emissive_texture_           = resolve_texture_or_default(resources, mat.emissive_texture_, white),
    };
}

std::shared_ptr<const ResolvedScene> resolve_scene(const ResourceManager& resources, const RenderData& data,
                                                   std::shared_ptr<RenderStats> stats = nullptr) {
    auto resolved            = std::make_shared<ResolvedScene>();
    resolved->data           = data;
    resolved->camera_frustum = Frustum::from_view_projection(data.camera_.projection_ * data.camera_.view_);
    resolved->stats          = std::move(stats);

    if (data.environment_.skybox_.value_ != 0) {
        resolved->skybox = resources.find_texture(data.environment_.skybox_);
        if (!resolved->skybox) {
            rhi::log::error("Environment references an invalid skybox texture: {}", data.environment_.skybox_.value_);
            throw std::invalid_argument("Environment references an invalid skybox texture");
        }
    }

    resolved->meshes.reserve(data.meshes_.size());
    for (const auto& m : data.meshes_) {
        const auto* mesh = resources.find_mesh(m.mesh_);
        if (!mesh || m.materials_.empty()) {
            rhi::log::error("Render item references an invalid resource (mesh: {}, materials: {})",
                            m.mesh_.value_, m.materials_.size());
            throw std::invalid_argument("Render item references an invalid resource");
        }
        const glm::mat4 normal_matrix = glm::mat4(glm::transpose(glm::inverse(glm::mat3(m.world_transform_))));
        for (std::size_t si = 0; si < mesh->submeshes.size(); ++si) {
            const auto& sub        = mesh->submeshes[si];
            const std::size_t slot = sub.material_slot_ < m.materials_.size() ? sub.material_slot_ : 0u;
            const auto mat_handle  = m.materials_[slot];
            const auto* mat        = resources.find_material(mat_handle);
            if (!mat) {
                rhi::log::error("Render item references an invalid material: {}", mat_handle.value_);
                throw std::invalid_argument("Render item references an invalid resource");
            }
            const AABB& local_sub_bounds = si < mesh->submesh_bounds.size() ? mesh->submesh_bounds[si] : mesh->local_bounds;
            resolved->meshes.push_back(MeshDraw{
                .mesh            = mesh,
                .index_offset    = sub.index_offset_,
                .index_count     = sub.index_count_,
                .material        = resolve_material(resources, *mat),
                .world_transform = m.world_transform_,
                .normal_matrix   = normal_matrix,
                .world_bounds    = local_sub_bounds.transformed(m.world_transform_),
                .entity_id       = m.entity_id_,
            });
        }
    }

    constexpr AABB kUnitQuadBounds{ { -0.5f, -0.5f, 0.0f }, { 0.5f, 0.5f, 0.0f } };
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
        const glm::vec2 pivot_offset = s.pivot_ - glm::vec2(0.5f);
        const glm::mat4 sprite_model = s.world_transform_ *
            glm::translate(glm::mat4(1.0f), glm::vec3(-pivot_offset.x, -pivot_offset.y, 0.0f));
        resolved->sprites.push_back({
            tex,
            s.color_, s.uv_rect_, s.pivot_,
            { s.flip_x_ ? 1.0f : 0.0f, s.flip_y_ ? 1.0f : 0.0f },
            s.sorting_order_,
            s.world_transform_,
            kUnitQuadBounds.transformed(sprite_model),
            s.entity_id_,
        });
    }

    // Sprites sorted by sorting_order (stable preserves scene order for equal keys).
    std::stable_sort(resolved->sprites.begin(), resolved->sprites.end(),
        [](const SpriteDraw& a, const SpriteDraw& b) {
            return a.sorting_order < b.sorting_order;
        });

    resolved->ui_quads.reserve(data.ui_quads_.size());
    for (const auto& q : data.ui_quads_) {
        const Texture* tex = nullptr;
        if (q.texture_.value_ != 0) {
            tex = resources.find_texture(q.texture_);
            if (!tex) {
                rhi::log::error("UIQuad references an invalid texture: {}", q.texture_.value_);
                throw std::invalid_argument("UIQuad references an invalid texture");
            }
        }
        resolved->ui_quads.push_back(UIQuadDraw{
            .texture       = tex,
            .rect          = q.rect_,
            .uv_rect       = q.uv_rect_,
            .color         = q.color_,
            .clip_rect     = q.clip_rect_,
            .sorting_order = q.sorting_order_,
            .shader_mode   = q.shader_mode_,
            .px_range      = q.px_range_,
        });
    }
    std::stable_sort(resolved->ui_quads.begin(), resolved->ui_quads.end(),
        [](const UIQuadDraw& a, const UIQuadDraw& b) {
            return a.sorting_order < b.sorting_order;
        });

    if (resolved->stats) {
        resolved->stats->meshes_submitted   = static_cast<std::uint32_t>(resolved->meshes.size());
        resolved->stats->sprites_submitted  = static_cast<std::uint32_t>(resolved->sprites.size());
        resolved->stats->ui_quads_submitted = static_cast<std::uint32_t>(resolved->ui_quads.size());
    }

    return resolved;
}

} // namespace

Renderer::Renderer(rhi::Device& device)
    : device_(device),
      resources_(device),
      shadow_pass_(device),
      ibl_baker_(device),
      gbuffer_pass_(device),
      gtao_pass_(device),
      deferred_lighting_pass_(device),
      skybox_pass_(device),
      transparent_pass_(device),
      sprite_pass_(device),
      taa_pass_(device),
      bloom_pass_(device),
      tone_mapping_pass_(device),
      fxaa_pass_(device),
      cas_pass_(device),
      ui_pass_(device),
      grid_pass_(device),
      debug_pass_(device),
      pick_pass_(device),
      transient_pool_(device),
      frame_graph_(transient_pool_),
      frames_(device) {
    rhi::log::debug("Renderer: initialized (Frame Graph, Deferred PBR)");
}

Renderer::~Renderer() { rhi::log::debug("Renderer: shutting down"); }

MeshHandle     Renderer::create_mesh(const MeshData& data)                      { return resources_.create_mesh(data); }
void           Renderer::destroy_mesh(MeshHandle mesh)                          { resources_.destroy_mesh(mesh); }
MaterialHandle Renderer::create_material(const Material& material)              { return resources_.create_material(material); }
void           Renderer::update_material(MaterialHandle h, const Material& mat) { resources_.update_material(h, mat); }
void           Renderer::destroy_material(MaterialHandle material)              { resources_.destroy_material(material); }
TextureHandle  Renderer::create_texture(const TextureData& texture)             { return resources_.create_texture(texture); }
void           Renderer::destroy_texture(TextureHandle texture)                 { resources_.destroy_texture(texture); }

void Renderer::begin_frame() {
    auto& frame   = frames_.begin_frame();
    frame_failed_ = false;
    transient_pool_.begin_frame(frames_.frame_index(),
        [&frame](std::shared_ptr<const void> obj) { frame.defer_release(std::move(obj)); });
}

void Renderer::end_frame() {
    if (frames_.in_frame() && frame_failed_) {
        throw std::logic_error("The current frame failed to record; call abort_frame()");
    }
    frames_.end_frame();
}

void Renderer::abort_frame() {
    frames_.abort_frame();
    frame_failed_ = false;
}

void Renderer::reset_temporal_history() {
    has_prev_view_proj_ = false;
    taa_frame_index_    = 0;
    prev_entity_transforms_.clear();
    taa_pass_.reset_history();
    gtao_pass_.reset_history();
}

void Renderer::add_scene_passes(fg::FrameGraph& graph, fg::Blackboard& blackboard, const RenderData& data) {
    // Handle resolution & validation happens before recording; invalid handles leave the command buffer untouched.
    auto stats    = std::make_shared<RenderStats>();
    auto resolved = resolve_scene(resources_, data, stats);
    last_stats_   = std::move(stats);
    const MainTargetData output_target = blackboard.get<MainTargetData>();
    if (!output_target.color || output_target.width == 0 || output_target.height == 0) {
        return;
    }

    const bool has_3d_meshes       = !resolved->meshes.empty();
    const bool use_transient_depth = output_target.is_backbuffer || !output_target.depth;
    const bool depth_can_sample    = use_transient_depth || output_target.depth_sampleable;
    const bool use_taa             = has_3d_meshes && depth_can_sample && data.environment_.anti_aliasing_ == AntiAliasingMode::TAA;
    const bool use_fxaa            = data.environment_.anti_aliasing_ == AntiAliasingMode::FXAA;
    const bool use_ao              = has_3d_meshes && depth_can_sample && data.environment_.ao_enabled_;
    const bool use_cas             = data.environment_.cas_enabled_ && data.environment_.cas_sharpness_ > 0.0f;
    if (use_taa != (last_aa_mode_ == AntiAliasingMode::TAA)) {
        reset_temporal_history();
    }
    if (use_ao != last_ao_enabled_) {
        gtao_pass_.reset_history();
    }
    last_aa_mode_    = use_taa ? AntiAliasingMode::TAA : data.environment_.anti_aliasing_;
    last_ao_enabled_ = use_ao;

    const glm::mat4 unjittered_vp = data.camera_.projection_ * data.camera_.view_;
    glm::mat4 jittered_proj       = data.camera_.projection_;
    if (use_taa) {
        const std::uint64_t sample_idx = (taa_frame_index_ % 8u) + 1u;
        const float jitter_x = (halton(sample_idx, 2u) - 0.5f) * 2.0f / static_cast<float>(output_target.width);
        const float jitter_y = (halton(sample_idx, 3u) - 0.5f) * 2.0f / static_cast<float>(output_target.height);
        jittered_proj[2][0] += jitter_x;
        jittered_proj[2][1] += jitter_y;
    }
    auto mutable_resolved = std::const_pointer_cast<ResolvedScene>(resolved);
    mutable_resolved->unjittered_view_proj = unjittered_vp;
    mutable_resolved->jittered_view_proj   = jittered_proj * data.camera_.view_;
    mutable_resolved->prev_view_proj       = has_prev_view_proj_ ? prev_view_proj_ : unjittered_vp;
    mutable_resolved->has_prev_view_proj   = has_prev_view_proj_;
    for (auto& m : mutable_resolved->meshes) {
        if (m.entity_id != 0u) {
            if (const auto it = prev_entity_transforms_.find(m.entity_id); it != prev_entity_transforms_.end()) {
                m.prev_world_transform = it->second;
            } else {
                m.prev_world_transform = m.world_transform;
            }
        } else {
            m.prev_world_transform = m.world_transform;
        }
    }
    fg::ImageHandle hdr_color{};
    fg::ImageHandle ldr_color{};
    fg::ImageHandle fxaa_color{};
    fg::ImageHandle scene_depth = output_target.depth;
    struct Empty {};
    graph.add_pass<Empty>("SceneTargets",
        [&](fg::Builder& builder, Empty&) {
            hdr_color = builder.create_image("HDRSceneColor", {
                .format = rhi::ImageFormat::RGBA16Float,
                .extent = { output_target.width, output_target.height, 1 },
            });
            if (use_fxaa || use_cas) {
                ldr_color = builder.create_image("LDRSceneColor", {
                    .format = rhi::ImageFormat::RGBA8UNorm,
                    .extent = { output_target.width, output_target.height, 1 },
                });
            }
            if (use_fxaa && use_cas) {
                fxaa_color = builder.create_image("FXAASceneColor", {
                    .format = rhi::ImageFormat::RGBA8UNorm,
                    .extent = { output_target.width, output_target.height, 1 },
                });
            }
            if (use_transient_depth) {
                scene_depth = builder.create_image("SceneDepth", {
                    .format = rhi::ImageFormat::D32Float,
                    .extent = { output_target.width, output_target.height, 1 },
                });
            }
        },
        [](const Empty&, const fg::Resources&, RenderContext&) {});

    blackboard.set<MainTargetData>(MainTargetData{
        .color            = hdr_color,
        .depth            = scene_depth,
        .width            = output_target.width,
        .height           = output_target.height,
        .depth_sampleable = depth_can_sample,
    });
    if (has_3d_meshes) {
        shadow_pass_.add_to_graph(graph, blackboard, resolved);
        ibl_baker_.add_to_graph(graph, blackboard, resolved);
        gbuffer_pass_.add_to_graph(graph, blackboard, resolved);
        if (use_ao) {
            const auto& gbuffer = blackboard.get<GBufferData>();
            const fg::ImageHandle ao_map = gtao_pass_.add_to_graph(
                graph, gbuffer.depth, gbuffer.normal, gbuffer.velocity,
                output_target.width, output_target.height,
                jittered_proj, data.camera_.view_,
                data.environment_.ao_radius_, data.environment_.ao_intensity_,
                taa_frame_index_, use_taa, resolved->has_prev_view_proj);
            if (ao_map) {
                blackboard.set<AOData>(AOData{ .ao_map = ao_map });
            }
        }
        deferred_lighting_pass_.add_to_graph(graph, blackboard, resolved);
        skybox_pass_.add_to_graph(graph, blackboard, resolved);
        transparent_pass_.add_to_graph(graph, blackboard, resolved);
    } else {
        // Pure 2D / empty scene fast path: skip Shadow, IBL, 6-MRT GBuffer, GTAO, and Deferred Lighting.
        const glm::vec3 clear_linear = srgb_to_linear(glm::vec3(data.environment_.clear_color_));
        graph.add_graphics_pass<Empty>("ClearScene",
            [&](fg::GraphicsBuilder& builder, Empty&) {
                builder.write_color(0, hdr_color, {
                    .load  = rhi::LoadOp::Clear,
                    .clear = { clear_linear.r, clear_linear.g, clear_linear.b, 1.0f },
                });
                if (scene_depth) {
                    builder.write_depth(scene_depth, { .load = rhi::LoadOp::Clear, .clear = 1.0f });
                }
            },
            [](const Empty&, const fg::Resources&, RenderContext&) {});
        skybox_pass_.add_to_graph(graph, blackboard, resolved);
    }
    sprite_pass_.add_to_graph(graph, blackboard, resolved);
    blackboard.set<MainTargetData>(output_target);

    if (use_taa) {
        const auto& gbuffer = blackboard.get<GBufferData>();
        hdr_color = taa_pass_.add_to_graph(graph, hdr_color, gbuffer.velocity, gbuffer.depth,
                                           output_target.width, output_target.height,
                                           resolved->unjittered_view_proj, resolved->prev_view_proj,
                                           resolved->has_prev_view_proj);
    }

    if (use_taa) {
        prev_view_proj_     = unjittered_vp;
        has_prev_view_proj_ = true;
        prev_entity_transforms_.clear();
        for (const auto& m : resolved->meshes) {
            if (m.entity_id != 0u) {
                prev_entity_transforms_[m.entity_id] = m.world_transform;
            }
        }
        ++taa_frame_index_;
    }

    fg::ImageHandle bloom_chain{};
    const bool use_bloom = data.environment_.hdr_enabled_ && data.environment_.bloom_enabled_;
    if (use_bloom) {
        bloom_chain = bloom_pass_.add_to_graph(graph, hdr_color, output_target.width, output_target.height,
                                               data.environment_.bloom_threshold_);
    }
    const fg::ImageHandle tone_map_output = (use_fxaa || use_cas) ? ldr_color : output_target.color;
    tone_mapping_pass_.add_to_graph(
        graph, hdr_color, bloom_chain, tone_map_output, data.environment_.exposure_,
        use_bloom ? data.environment_.bloom_intensity_ : 0.0f,
        data.environment_.hdr_enabled_);
    if (use_fxaa) {
        fxaa_pass_.add_to_graph(graph, ldr_color, use_cas ? fxaa_color : output_target.color,
                                output_target.width, output_target.height);
    }
    if (use_cas) {
        cas_pass_.add_to_graph(graph, use_fxaa ? fxaa_color : ldr_color, output_target.color,
                               output_target.width, output_target.height, data.environment_.cas_sharpness_);
    }
    ui_pass_.add_to_graph(graph, resolved, output_target.color, output_target.width, output_target.height);
}

void Renderer::add_pick_passes(fg::FrameGraph& graph, fg::Blackboard& blackboard, const RenderData& data,
                               const PickRequest& request) {
    auto resolved = resolve_scene(resources_, data);
    pick_pass_.add_to_graph(graph, blackboard, resolved, request);
}

std::uint32_t Renderer::wait_and_read_pick_id() {
    frames_.wait_idle();
    return pick_pass_.read_result();
}

void Renderer::add_debug_pass(fg::FrameGraph& graph, fg::Blackboard& blackboard,
                              const CameraData& camera, const DebugDrawData& debug_data) {
    debug_pass_.add_to_graph(graph, blackboard, camera, debug_data);
}

void Renderer::add_grid_pass(fg::FrameGraph& graph, fg::Blackboard& blackboard,
                             const CameraData& camera, const EditorGridSettings& settings) {
    grid_pass_.add_to_graph(graph, blackboard, camera, settings);
}

void Renderer::execute_graph(const std::function<void(fg::FrameGraph&, fg::Blackboard&)>& build_fn) {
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

void Renderer::render(const RenderData& data, std::uint32_t width, std::uint32_t height, const RenderHooks& hooks) {
    render(data, nullptr, width, height, hooks);
}

void Renderer::render(const RenderData& data, const RenderAttachments& attachments, const RenderHooks& hooks) {
    render(data, &attachments, attachments.width, attachments.height, hooks);
}

void Renderer::render(const RenderData& data, const RenderAttachments* attachments,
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

} // namespace vulchovy::render
