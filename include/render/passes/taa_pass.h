#pragma once

#include "render/passes/pass.h"
#include "rhi/image.h"
#include "rhi/sampler.h"

#include <array>
#include <cstdint>
#include <glm/mat4x4.hpp>
#include <memory>

namespace vulchovy::render {

class TAAPass final : public Pass {
public:
    explicit TAAPass(rhi::Device& device);

    const char* name() const override { return "TAAPass"; }
    void add_to_graph(fg::FrameGraph&, fg::Blackboard&,
                      const std::shared_ptr<const ResolvedScene>&) override {}

    fg::ImageHandle add_to_graph(fg::FrameGraph& graph, fg::ImageHandle current_color,
                                 fg::ImageHandle velocity, fg::ImageHandle depth,
                                 std::uint32_t width, std::uint32_t height,
                                 const glm::mat4& unjittered_view_proj, const glm::mat4& prev_view_proj,
                                 bool history_valid_hint = true);

    void reset_history() noexcept { history_valid_ = false; }

private:
    void ensure_history(std::uint32_t width, std::uint32_t height);

    rhi::Device&                               device_;
    std::shared_ptr<rhi::Sampler>              linear_sampler_;
    std::shared_ptr<rhi::Sampler>              nearest_sampler_;
    std::array<std::shared_ptr<rhi::Image>, 2> history_images_;
    std::uint32_t                              width_         = 0;
    std::uint32_t                              height_        = 0;
    std::uint32_t                              write_index_   = 0;
    bool                                       history_valid_ = false;
};

} // namespace vulchovy::render
