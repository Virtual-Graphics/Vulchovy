#pragma once

#include "render/frame_graph/frame_graph.h"
#include "render/render_blackboard.h"
#include "render/render_data.h"
#include "render/render_target.h"
#include "render/resources/material.h"
#include "render/resources/mesh_data.h"
#include "render/resources/resources_handle.h"
#include "render/resources/texture_data.h"

#include <cstdint>
#include <functional>
#include <memory>

namespace vulchovy::rhi {
class Device;
} // namespace vulchovy::rhi

namespace vulchovy::render {

struct RenderHooks {
    // Invoked after built-in scene passes (Shadow -> Forward -> Sprite) are added to the FrameGraph.
    std::function<void(fg::FrameGraph&, fg::Blackboard&)> after_scene;
};

struct PickRequest {
    std::uint32_t x = 0;
    std::uint32_t y = 0;
};

class Renderer {
public:
    explicit Renderer(rhi::Device& device);
    ~Renderer();

    MeshHandle create_mesh(const MeshData& data);
    void destroy_mesh(MeshHandle mesh);

    MaterialHandle create_material(const Material& material);
    void update_material(MaterialHandle handle, const Material& material);
    void destroy_material(MaterialHandle material);

    TextureHandle create_texture(const TextureData& texture);
    void destroy_texture(TextureHandle texture);

    // end_frame() 返回不代表 GPU 已完成。render()/execute_graph() 录制失败后该帧只能 abort_frame()。
    void begin_frame();
    void end_frame();
    void abort_frame();

    void render(const RenderData& data, std::uint32_t width, std::uint32_t height,
                const RenderHooks& hooks = {});
    void render(const RenderData& data, const RenderAttachments& attachments,
                const RenderHooks& hooks = {});

    // Builds, compiles, and executes a custom FrameGraph within the active frame,
    // sharing the renderer's CommandBuffer, UniformArena, and TransientPool.
    void execute_graph(const std::function<void(fg::FrameGraph&, fg::Blackboard&)>& build_fn);

    // Adds the built-in scene passes (Shadow -> Forward -> Sprite) to an external FrameGraph.
    // Expects fg::MainTargetData to be registered on blackboard.
    void add_scene_passes(fg::FrameGraph& graph, fg::Blackboard& blackboard, const RenderData& data);

    // Adds PickPass + PickReadbackPass to an external FrameGraph using MainTargetData on blackboard.
    void add_pick_passes(fg::FrameGraph& graph, fg::Blackboard& blackboard, const RenderData& data,
                         const PickRequest& request);
    // Waits for submitted GPU work and returns the entity ID (0 = background) from the last pick pass.
    std::uint32_t wait_and_read_pick_id();

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace vulchovy::render
