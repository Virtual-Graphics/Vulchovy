#pragma once

#include "render/passes/pass.h"
#include "rhi/sampler.h"

#include <cstdint>
#include <memory>

namespace vulchovy::render {

class CASPass final : public Pass {
public:
    explicit CASPass(rhi::Device& device);

    const char* name() const override { return "CASPass"; }
    void add_to_graph(fg::FrameGraph&, fg::Blackboard&,
                      const std::shared_ptr<const ResolvedScene>&) override {}

    void add_to_graph(fg::FrameGraph& graph, fg::ImageHandle ldr_color, fg::ImageHandle output_color,
                      std::uint32_t width, std::uint32_t height, float sharpness);

private:
    std::shared_ptr<rhi::Sampler> sampler_;
};

} // namespace vulchovy::render
