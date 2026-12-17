#pragma once

#include "render/camera.h"
#include "render/passes/pass.h"

namespace vulchovy::render {

struct EditorGridSettings {
    float minor_step  = 1.0f;
    float major_step  = 10.0f;
    float grid_radius = 160.0f;
    float fade_start  = 45.0f;
};

class GridPass final : public Pass {
public:
    explicit GridPass(rhi::Device& device);

    const char* name() const override { return "GridPass"; }
    void add_to_graph(fg::FrameGraph&, fg::Blackboard&,
                      const std::shared_ptr<const ResolvedScene>&) override {}
    void add_to_graph(fg::FrameGraph& graph, fg::Blackboard& blackboard,
                      const CameraData& camera, const EditorGridSettings& settings = {});
};

} // namespace vulchovy::render
