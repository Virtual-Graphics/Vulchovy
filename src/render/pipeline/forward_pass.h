#pragma once

#include "rhi/buffer.h"
#include "render/pipeline/pass.h"

#include <memory>

namespace vulchovy::rhi {
class Device;
} // namespace vulchovy::rhi

namespace vulchovy::render {

class ForwardPass : public Pass {
public:
    explicit ForwardPass(rhi::Device& device);

    const char* name() const override { return "ForwardPass"; }

    void prepare(PassContext& ctx) override;
    void draw(PassContext& ctx, const DrawItem& item) override;

private:
    void upload_scene(PassContext& ctx);

    std::shared_ptr<rhi::Buffer> camera_buf_;    // binding 0: CameraBlock
    std::shared_ptr<rhi::Buffer> scene_buf_;     // binding 1: SceneBlock
    std::shared_ptr<rhi::Buffer> per_draw_buf_;  // binding 2: PerDrawBlock
    rhi::Device& device_;
};

} // namespace vulchovy::render
