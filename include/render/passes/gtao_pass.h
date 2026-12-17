#pragma once

#include "render/passes/pass.h"
#include "rhi/image.h"
#include "rhi/sampler.h"

#include <array>
#include <cstdint>
#include <glm/mat4x4.hpp>
#include <memory>

namespace vulchovy::render {

class GTAOPass final : public Pass {
public:
    explicit GTAOPass(rhi::Device& device);

    const char* name() const override { return "GTAOPass"; }
    void add_to_graph(fg::FrameGraph&, fg::Blackboard&,
                      const std::shared_ptr<const ResolvedScene>&) override {}

    fg::ImageHandle add_to_graph(fg::FrameGraph& graph, fg::ImageHandle depth, fg::ImageHandle normal,
                                 fg::ImageHandle velocity, std::uint32_t width, std::uint32_t height,
                                 const glm::mat4& proj, const glm::mat4& view,
                                 float radius, float intensity, std::uint64_t frame_index,
                                 bool use_temporal, bool temporal_valid_hint);

    void reset_history() noexcept { history_valid_ = false; }

private:
    class DenoisePass final : public Pass {
    public:
        DenoisePass();
        const char* name() const override { return "GTAODenoisePass"; }
        void add_to_graph(fg::FrameGraph&, fg::Blackboard&,
                          const std::shared_ptr<const ResolvedScene>&) override {}
        using Pass::get_or_create_pipeline;
    };

    void ensure_history(std::uint32_t width, std::uint32_t height);

    rhi::Device&                               device_;
    DenoisePass                                denoise_pass_;
    std::shared_ptr<rhi::Sampler>              linear_sampler_;
    std::shared_ptr<rhi::Sampler>              nearest_sampler_;
    std::array<std::shared_ptr<rhi::Image>, 2> history_images_;
    std::uint32_t                              width_         = 0;
    std::uint32_t                              height_        = 0;
    std::uint32_t                              write_index_   = 0;
    bool                                       history_valid_ = false;
};

} // namespace vulchovy::render
