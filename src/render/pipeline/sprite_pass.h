#pragma once

#include "rhi/buffer.h"
#include "render/pipeline/pass.h"
#include "render/resources/texture.h"

#include <memory>

namespace vulchovy::rhi {
class Device;
} // namespace vulchovy::rhi

namespace vulchovy::render {

class SpritePass : public Pass {
public:
    explicit SpritePass(rhi::Device& device);

    const char* name() const override { return "SpritePass"; }
    bool enabled(const RenderData& data) const override;

    void prepare(PassContext& ctx) override;
    void draw(PassContext& ctx, const DrawItem& item) override;

private:
    rhi::Device& device_;
    std::shared_ptr<rhi::Buffer> camera_buf_;    // binding 0: CameraBlock
    std::shared_ptr<rhi::Buffer> per_draw_buf_;  // binding 1: PerDrawBlock
    std::shared_ptr<rhi::Buffer> quad_vertices_;
    std::shared_ptr<rhi::Buffer> quad_indices_;
    std::unique_ptr<Texture> white_texture_;
};

} // namespace vulchovy::render
