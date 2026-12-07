#pragma once

#include "render/passes/pass.h"
#include "rhi/sampler.h"

#include <memory>

namespace vulchovy::render {

class ToneMappingPass final : public Pass {
public:
    explicit ToneMappingPass(rhi::Device& device);

    const char* name() const override { return "ToneMappingPass"; }
    void add_to_graph(fg::FrameGraph&, fg::Blackboard&,
                      const std::shared_ptr<const ResolvedScene>&) override {}

    void add_to_graph(fg::FrameGraph& graph, fg::ImageHandle hdr_color, fg::ImageHandle bloom_chain,
                      fg::ImageHandle output_color, float exposure, float bloom_intensity,
                      bool tonemap_enabled = true);

private:
    std::shared_ptr<rhi::Sampler> sampler_;
};

} // namespace vulchovy::render
