#pragma once

#include "render/passes/pass.h"
#include "rhi/sampler.h"

#include <memory>

namespace vulchovy::rhi {
class Device;
} // namespace vulchovy::rhi

namespace vulchovy::render {

class TransparentPass final : public Pass {
public:
    explicit TransparentPass(rhi::Device& device);
    ~TransparentPass() override = default;

    const char* name() const override { return "TransparentPass"; }
    void add_to_graph(fg::FrameGraph& graph, fg::Blackboard& blackboard,
                      const std::shared_ptr<const ResolvedScene>& scene) override;

private:
    std::shared_ptr<rhi::Sampler> shadow_sampler_;
    std::shared_ptr<rhi::Sampler> ibl_cube_sampler_;
    std::shared_ptr<rhi::Sampler> brdf_lut_sampler_;
};

} // namespace vulchovy::render
