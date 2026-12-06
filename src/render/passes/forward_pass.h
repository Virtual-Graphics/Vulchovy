#pragma once

#include "render/passes/pass.h"

#include <memory>

namespace vulchovy::rhi {
class Device;
class Sampler;
} // namespace vulchovy::rhi

namespace vulchovy::render {

class ForwardPass final : public Pass {
public:
    explicit ForwardPass(rhi::Device& device);
    ~ForwardPass() override = default;

    const char* name() const override { return "ForwardPass"; }
    void add_to_graph(fg::FrameGraph& graph, fg::Blackboard& blackboard,
                      const std::shared_ptr<const ResolvedScene>& scene) override;

private:
    std::shared_ptr<rhi::Sampler> shadow_sampler_;
};

} // namespace vulchovy::render
