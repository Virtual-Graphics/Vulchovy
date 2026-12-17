#pragma once

#include "render/frame/frame_manager.h"
#include "render/frame_graph/frame_graph.h"
#include "render/frame_graph/transient_pool.h"
#include "render/ibl_baker.h"
#include "render/passes/bloom_pass.h"
#include "render/passes/cas_pass.h"
#include "render/passes/debug_pass.h"
#include "render/passes/deferred_lighting_pass.h"
#include "render/passes/fxaa_pass.h"
#include "render/passes/gbuffer_pass.h"
#include "render/passes/grid_pass.h"
#include "render/passes/gtao_pass.h"
#include "render/passes/pick_pass.h"
#include "render/passes/shadow_pass.h"
#include "render/passes/skybox_pass.h"
#include "render/passes/sprite_pass.h"
#include "render/passes/taa_pass.h"
#include "render/passes/tone_mapping_pass.h"
#include "render/passes/transparent_pass.h"
#include "render/passes/ui_pass.h"
#include "render/render_blackboard.h"
#include "render/render_data.h"
#include "render/render_target.h"
#include "render/resources/material.h"
#include "render/resources/mesh_data.h"
#include "render/resources/resource_manager.h"
#include "render/resources/resources_handle.h"
#include "render/resources/texture_data.h"

#include <cstdint>
#include <functional>
#include <unordered_map>

namespace vulchovy::rhi {
class Device;
} // namespace vulchovy::rhi

namespace vulchovy::render {

struct RenderHooks {
    // Invoked after built-in scene passes (Shadow -> Forward -> Sprite) are added to the FrameGraph.
    std::function<void(fg::FrameGraph&, fg::Blackboard&)> after_scene;
};

class Renderer {
public:
    explicit Renderer(rhi::Device& device);
    ~Renderer();
    Renderer(const Renderer&) = delete;
    Renderer& operator=(const Renderer&) = delete;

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

    // Adds DebugPass (debug lines) to an external FrameGraph using MainTargetData on blackboard.
    void add_debug_pass(fg::FrameGraph& graph, fg::Blackboard& blackboard,
                        const CameraData& camera, const DebugDrawData& debug_data);

    // Adds GridPass (camera-snapped infinite reference grid) using MainTargetData on blackboard.
    void add_grid_pass(fg::FrameGraph& graph, fg::Blackboard& blackboard,
                       const CameraData& camera, const EditorGridSettings& settings = {});

    // Invalidates cross-frame temporal history (e.g. TAA) on scene change, camera cut, or play-mode switch.
    void reset_temporal_history();

    // Returns draw & culling statistics from the most recent add_scene_passes() / render() call.
    [[nodiscard]] RenderStats last_stats() const noexcept {
        return last_stats_ ? *last_stats_ : RenderStats{};
    }

private:
    void render(const RenderData& data, const RenderAttachments* attachments,
                std::uint32_t width, std::uint32_t height, const RenderHooks& hooks);

    rhi::Device&         device_;
    ResourceManager      resources_;
    ShadowPass           shadow_pass_;
    IBLBaker             ibl_baker_;
    GBufferPass          gbuffer_pass_;
    GTAOPass             gtao_pass_;
    DeferredLightingPass deferred_lighting_pass_;
    SkyboxPass           skybox_pass_;
    TransparentPass      transparent_pass_;
    SpritePass           sprite_pass_;
    TAAPass              taa_pass_;
    BloomPass            bloom_pass_;
    ToneMappingPass      tone_mapping_pass_;
    FXAAPass             fxaa_pass_;
    CASPass              cas_pass_;
    UIPass               ui_pass_;
    GridPass             grid_pass_;
    DebugPass            debug_pass_;
    PickPass             pick_pass_;
    fg::TransientPool            transient_pool_;
    fg::FrameGraph               frame_graph_;
    fg::Blackboard               blackboard_;
    std::shared_ptr<RenderStats> last_stats_;
    // 声明在最后，因此最先析构：先等待 in-flight 帧完成，再释放 FrameGraph、TransientPool、各 Pass 和资源。
    FrameManager      frames_;
    std::uint64_t                               taa_frame_index_    = 0;
    glm::mat4                                   prev_view_proj_{ 1.0f };
    bool                                        has_prev_view_proj_ = false;
    AntiAliasingMode                            last_aa_mode_       = AntiAliasingMode::None;
    bool                                        last_ao_enabled_    = false;
    std::unordered_map<std::uint32_t, glm::mat4> prev_entity_transforms_;
    bool              frame_failed_ = false;
};

} // namespace vulchovy::render
