#pragma once

#include "render/passes/pass.h"
#include "rhi/sampler.h"

#include <memory>

namespace vulchovy::render {

class SkyboxPass final : public Pass {
public:
    explicit SkyboxPass(rhi::Device& device);

    const char* name() const override { return "SkyboxPass"; }
    void add_to_graph(fg::FrameGraph& graph, fg::Blackboard& blackboard,
                      const std::shared_ptr<const ResolvedScene>& scene) override;

private:
    std::shared_ptr<rhi::Sampler> equirect_sampler_;
};

} // namespace vulchovy::render
