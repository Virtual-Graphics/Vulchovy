#include "render/passes/pick_pass.h"

#include "render/render_blackboard.h"
#include "render/resources/mesh_gpu.h"
#include "render/shaders/embedded_shaders.h"

#include <algorithm>
#include <cstddef>
#include <cstring>
#include <glm/gtc/matrix_transform.hpp>
#include <span>

namespace vulchovy::render {
namespace {

struct alignas(16) CameraUBO {
    glm::mat4 view_proj;
    glm::vec4 position;
};

struct alignas(16) MeshPickPerDrawUBO {
    glm::mat4  model;
    glm::uvec4 entity_id;
};

struct alignas(16) SpritePickPerDrawUBO {
    glm::mat4  model;
    glm::vec4  color;
    glm::vec4  uv_rect;
    glm::vec2  flip;
    glm::uvec2 entity_id;
};

struct SpriteVertex {
    glm::vec2 position_;
    glm::vec2 uv_;
};

constexpr std::uint32_t kCameraBinding  = 0;
constexpr std::uint32_t kPerDrawBinding = 1;
constexpr std::uint32_t kTextureSlot    = 0;
constexpr std::uint16_t kQuadIndices[]{ 0, 1, 2, 2, 3, 0 };

} // namespace

PickPass::MeshStage::MeshStage() {
    pipeline_desc_.vertex_layout = mesh_vertex_layout();
    pipeline_desc_.depth         = { .test = true, .write = false, .func = rhi::CompareOp::LessEqual };
    pipeline_desc_.blend         = { .enabled = false };
    set_shaders(shaders::pick_mesh_vert, shaders::pick_mesh_frag);
}

PickPass::SpriteStage::SpriteStage() {
    pipeline_desc_.vertex_layout = {
        .bindings   = { { 0, sizeof(SpriteVertex) } },
        .attributes = {
            { 0, 0, rhi::VertexFormat::Float32x2, offsetof(SpriteVertex, position_) },
            { 1, 0, rhi::VertexFormat::Float32x2, offsetof(SpriteVertex, uv_) },
        },
    };
    pipeline_desc_.depth = { .test = true, .write = false, .func = rhi::CompareOp::LessEqual };
    pipeline_desc_.blend = { .enabled = false };
    set_shaders(shaders::pick_sprite_vert, shaders::pick_sprite_frag);
}

PickPass::PickPass(rhi::Device& device) {
    const SpriteVertex vertices[]{
        { { -0.5f, -0.5f }, { 0.0f, 0.0f } },
        {  { 0.5f, -0.5f }, { 1.0f, 0.0f } },
        {   { 0.5f, 0.5f }, { 1.0f, 1.0f } },
        {  { -0.5f, 0.5f }, { 0.0f, 1.0f } },
    };
    const auto vertex_bytes = std::as_bytes(std::span{ vertices });
    const auto index_bytes  = std::as_bytes(std::span{ kQuadIndices });
    quad_vertices_ = device.create_buffer({ .size_bytes = vertex_bytes.size(), .usage = rhi::BufferUsage::Vertex });
    quad_indices_  = device.create_buffer({ .size_bytes = index_bytes.size(),  .usage = rhi::BufferUsage::Index });
    device.upload_buffer(*quad_vertices_, vertex_bytes);
    device.upload_buffer(*quad_indices_, index_bytes);

    const std::uint8_t white[4]{ 255, 255, 255, 255 };
    white_texture_ = Texture::create_rgba8_2d(device, 1, 1, white);

    readback_buffer_ = device.create_buffer({
        .size_bytes = sizeof(std::uint32_t),
        .usage      = rhi::BufferUsage::TransferDst,
        .memory     = rhi::BufferMemory::HostVisible,
    });
}

void PickPass::add_to_graph(fg::FrameGraph& graph, fg::Blackboard& blackboard,
                            const std::shared_ptr<const ResolvedScene>& scene,
                            const PickRequest& request) {
    const auto& main = blackboard.get<MainTargetData>();
    if (main.width == 0 || main.height == 0) return;

    const std::uint32_t clamped_x = std::min(request.x, main.width - 1);
    const std::uint32_t clamped_y = std::min(request.y, main.height - 1);

    struct PickPassData {
        fg::ImageHandle pick_id;
    };

    const auto& pick_data = graph.add_graphics_pass<PickPassData>(name(),
        [&](fg::GraphicsBuilder& builder, PickPassData& data) {
            data.pick_id = builder.create_image("PickIdBuffer", {
                .format = rhi::ImageFormat::R32UInt,
                .extent = { main.width, main.height, 1 },
            });
            builder.write_color(0, data.pick_id, {
                .load  = rhi::LoadOp::Clear,
                .clear = glm::uvec4{ 0u, 0u, 0u, 0u },
            });
            if (main.depth) {
                builder.read_depth(main.depth);
            }
        },
        [this, scene](const PickPassData&, const fg::Resources& res, RenderContext& ctx) {
            auto& cmd = ctx.commands();
            const auto& render_data = scene->data;
            ctx.push_uniform(kCameraBinding, CameraUBO{
                render_data.camera_.projection_ * render_data.camera_.view_,
                glm::vec4(render_data.camera_.position_, 1.0f),
            });

            if (!scene->meshes.empty()) {
                const auto formats = res.attachment_formats();
                rhi::GraphicsPipeline* back_cull_pipeline = nullptr;
                rhi::GraphicsPipeline* no_cull_pipeline   = nullptr;
                rhi::GraphicsPipeline* bound_pipeline     = nullptr;
                const MeshGPU*         bound_mesh         = nullptr;

                for (const auto& m : scene->meshes) {
                    if (m.entity_id == 0 || m.index_count == 0) continue;
                    if (!scene->camera_frustum.intersects(m.world_bounds)) continue;

                    rhi::GraphicsPipeline*& target_pipeline = m.material.double_sided_ ? no_cull_pipeline : back_cull_pipeline;
                    if (!target_pipeline) {
                        const auto cull = m.material.double_sided_ ? rhi::CullMode::None : rhi::CullMode::Back;
                        target_pipeline = &mesh_stage_.pipeline(ctx.device(), formats, cull);
                    }
                    if (bound_pipeline != target_pipeline) {
                        cmd.bind_pipeline(*target_pipeline);
                        bound_pipeline = target_pipeline;
                    }
                    ctx.push_uniform(kPerDrawBinding, MeshPickPerDrawUBO{
                        m.world_transform,
                        glm::uvec4(m.entity_id, 0u, 0u, 0u),
                    });
                    if (bound_mesh != m.mesh) {
                        cmd.bind_vertex_buffer(0, m.mesh->vertices);
                        cmd.bind_index_buffer(m.mesh->indices, rhi::IndexType::Uint32);
                        bound_mesh = m.mesh;
                    }
                    cmd.draw_indexed(m.index_count, m.index_offset);
                }
            }

            if (!scene->sprites.empty()) {
                cmd.bind_pipeline(sprite_stage_.pipeline(ctx.device(), res.attachment_formats()));
                cmd.bind_vertex_buffer(0, quad_vertices_);
                cmd.bind_index_buffer(quad_indices_, rhi::IndexType::Uint16);

                for (const auto& s : scene->sprites) {
                    if (s.entity_id == 0) continue;
                    if (!scene->camera_frustum.intersects(s.world_bounds)) continue;
                    const Texture& texture = s.texture != nullptr ? *s.texture : *white_texture_;
                    cmd.bind_sampled_image(kTextureSlot, texture.view(), texture.sampler());

                    const glm::vec2 pivot_offset = s.pivot - glm::vec2(0.5f);
                    const glm::mat4 model        = s.world_transform *
                        glm::translate(glm::mat4(1.0f), glm::vec3(-pivot_offset.x, -pivot_offset.y, 0.0f));

                    ctx.push_uniform(kPerDrawBinding, SpritePickPerDrawUBO{
                        model,
                        s.color,
                        s.uv_rect,
                        s.flip,
                        glm::uvec2(s.entity_id, 0u),
                    });
                    cmd.draw_indexed(static_cast<std::uint32_t>(std::size(kQuadIndices)));
                }
            }
        });

    struct ReadbackPassData {
        fg::ImageHandle pick_id;
    };

    graph.add_pass<ReadbackPassData>("PickReadbackPass",
        [&](fg::Builder& builder, ReadbackPassData& data) {
            builder.set_side_effect();
            data.pick_id = builder.read(pick_data.pick_id, rhi::ResourceUsage::TransferSrc);
        },
        [this, clamped_x, clamped_y](const ReadbackPassData& data, const fg::Resources& res, RenderContext& ctx) {
            ctx.commands().copy_image_to_buffer(res.image(data.pick_id), *readback_buffer_, {
                .x                   = static_cast<std::int32_t>(clamped_x),
                .y                   = static_cast<std::int32_t>(clamped_y),
                .width               = 1,
                .height              = 1,
                .buffer_offset_bytes = 0,
            });
        });
}

std::uint32_t PickPass::read_result() const {
    std::uint32_t id = 0;
    std::memcpy(&id, readback_buffer_->mapped().data(), sizeof(id));
    return id;
}

} // namespace vulchovy::render
