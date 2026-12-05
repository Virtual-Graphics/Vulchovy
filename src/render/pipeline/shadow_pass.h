#pragma once

#include "rhi/buffer.h"
#include "render/pipeline/pass.h"
#include "render/render_target.h"

#include <cstdint>
#include <memory>
#include <optional>

namespace vulchovy::rhi {
class Device;
class Sampler;
} // namespace vulchovy::rhi

namespace vulchovy::render {

class ShadowPass : public Pass {
public:
    explicit ShadowPass(rhi::Device& device);
    ~ShadowPass() override;

    const char* name() const override { return "ShadowPass"; }
    bool enabled(const RenderData& data) const override;

    void prepare(PassContext& ctx) override;
    void draw(PassContext& ctx, const DrawItem& item) override;

private:
    void ensure_target(std::uint32_t map_size);

    rhi::Device& device_;
    std::optional<RenderTarget> target_;
    std::shared_ptr<rhi::Sampler>  shadow_sampler_;
    std::shared_ptr<rhi::Buffer>   scene_buf_;     // binding 0: ShadowSceneBlock
    std::shared_ptr<rhi::Buffer>   per_draw_buf_;  // binding 1: PerDrawBlock
};

} // namespace vulchovy::render
