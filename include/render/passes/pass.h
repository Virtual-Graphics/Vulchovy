#pragma once

#include "render/frame_graph/frame_graph.h"
#include "render/render_data.h"
#include "render/resources/texture.h"
#include "rhi/command_buffer.h"
#include "rhi/device.h"
#include "rhi/pipeline.h"

#include <cstdint>
#include <glm/glm.hpp>
#include <memory>
#include <utility>
#include <vector>

namespace vulchovy::render {

struct MeshGPU;
struct Material;

// Resolved mesh draw: GPU resource pointers ready for recording.
struct MeshDraw {
    const MeshGPU*  mesh;
    const Material* material;
    glm::mat4       world_transform;
    std::uint32_t   entity_id = 0;
};

// Resolved sprite draw: texture pointer (null = pass white fallback) + display params.
struct SpriteDraw {
    const Texture* texture; // null = use pass white fallback
    glm::vec4      color;
    glm::vec4      uv_rect;
    glm::vec2      pivot;
    glm::vec2      flip; // {flip_x ? 1 : 0, flip_y ? 1 : 0}
    std::int32_t   sorting_order;
    glm::mat4      world_transform;
    std::uint32_t  entity_id = 0;
};

// Per-invocation resolved scene snapshot shared by all passes in one add_scene_passes() call.
struct ResolvedScene {
    RenderData              data;
    const Texture*          skybox = nullptr;
    std::vector<MeshDraw>   meshes;
    std::vector<SpriteDraw> sprites;
};

// Abstract base for Frame Graph feature passes.
// Holds persistent GPU state (shader desc + AttachmentFormats-keyed PSO cache) and registers into a FrameGraph.
class Pass {
public:
    virtual ~Pass() = default;
    Pass(const Pass&)            = delete;
    Pass& operator=(const Pass&) = delete;

    virtual const char* name() const = 0;
    virtual void add_to_graph(fg::FrameGraph& graph, fg::Blackboard& blackboard,
                              const std::shared_ptr<const ResolvedScene>& scene) = 0;

protected:
    Pass() = default;

    void set_shaders(const char* vertex_source, const char* fragment_source);
    rhi::GraphicsPipeline& get_or_create_pipeline(rhi::Device& device, const rhi::AttachmentFormats& formats);
    static void draw_mesh(rhi::CommandBuffer& commands, const MeshGPU& mesh);

    rhi::GraphicsPipelineDesc pipeline_desc_;

private:
    std::vector<std::pair<rhi::AttachmentFormats, std::shared_ptr<rhi::GraphicsPipeline>>> pipeline_cache_;
};

} // namespace vulchovy::render
