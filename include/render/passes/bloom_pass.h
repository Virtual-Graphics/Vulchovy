#pragma once

#include "render/passes/pass.h"
#include "rhi/sampler.h"

#include <cstdint>
#include <memory>

namespace vulchovy::render {

class BloomPass final {
public:
    explicit BloomPass(rhi::Device& device);

    fg::ImageHandle add_to_graph(fg::FrameGraph& graph, fg::ImageHandle hdr_color,
                                 std::uint32_t width, std::uint32_t height,
                                 float threshold);

private:
    class Stage final : public Pass {
    public:
        Stage(const char* name, const char* frag_shader, bool additive_blend);
        const char* name() const override { return name_; }
        void add_to_graph(fg::FrameGraph&, fg::Blackboard&,
                          const std::shared_ptr<const ResolvedScene>&) override {}
        rhi::GraphicsPipeline& pipeline(rhi::Device& device, const rhi::AttachmentFormats& formats) {
            return get_or_create_pipeline(device, formats);
        }

    private:
        const char* name_;
    };

    Stage prefilter_stage_;
    Stage downsample_stage_;
    Stage upsample_stage_;
    std::shared_ptr<rhi::Sampler> sampler_;
};

} // namespace vulchovy::render
