#pragma once

#include "render/passes/pass.h"

#include <memory>

namespace vulchovy::rhi {
class Device;
class Sampler;
} // namespace vulchovy::rhi

namespace vulchovy::render {

class DeferredLightingPass final : public Pass {
public:
    explicit DeferredLightingPass(rhi::Device& device);
    ~DeferredLightingPass() override = default;

    const char* name() const override { return "DeferredLightingPass"; }
    void add_to_graph(fg::FrameGraph& graph, fg::Blackboard& blackboard,
                      const std::shared_ptr<const ResolvedScene>& scene) override;

private:
    std::shared_ptr<rhi::Sampler> gbuffer_sampler_;
    std::shared_ptr<rhi::Sampler> shadow_sampler_;
    std::shared_ptr<rhi::Sampler> ibl_cube_sampler_;
    std::shared_ptr<rhi::Sampler> brdf_lut_sampler_;
};

} // namespace vulchovy::render
