#pragma once
#include "render/pipeline/pass.h"
#include <cstdint>
#include <memory>

namespace vulchovy::rhi {
class Device;
class RenderTarget;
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
    void finish(PassContext& ctx) override;

private:
    void ensure_target(std::uint32_t map_size);

    rhi::Device& device_;
    std::unique_ptr<rhi::RenderTarget> target_;
    std::shared_ptr<rhi::Sampler> shadow_sampler_;
    std::unique_ptr<Texture> shadow_texture_;
    std::uint32_t map_size_ = 0;
};

} // namespace vulchovy::render
