#pragma once

#include "render/passes/pass.h"

namespace vulchovy::rhi {
class Device;
} // namespace vulchovy::rhi

namespace vulchovy::render {

class GBufferPass final : public Pass {
public:
    explicit GBufferPass(rhi::Device& device);
    ~GBufferPass() override = default;

    const char* name() const override { return "GBufferPass"; }
    void add_to_graph(fg::FrameGraph& graph, fg::Blackboard& blackboard,
                      const std::shared_ptr<const ResolvedScene>& scene) override;
};

} // namespace vulchovy::render
