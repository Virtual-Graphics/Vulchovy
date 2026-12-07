#pragma once

#include "render/passes/pass.h"

namespace vulchovy::rhi {
class Device;
} // namespace vulchovy::rhi

namespace vulchovy::render {

class ShadowPass final : public Pass {
public:
    explicit ShadowPass(rhi::Device& device);
    ~ShadowPass() override = default;

    const char* name() const override { return "ShadowPass"; }
    void add_to_graph(fg::FrameGraph& graph, fg::Blackboard& blackboard,
                      const std::shared_ptr<const ResolvedScene>& scene) override;
};

} // namespace vulchovy::render
