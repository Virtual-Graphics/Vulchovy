#pragma once

#include "render/pipeline/pass.h"

#include <memory>

namespace vulchovy::rhi { class Device; }

namespace vulchovy::render {

class ForwardPass final : public MeshPass {
public:
    explicit ForwardPass(rhi::Device& device);

    const char* name() const override { return "ForwardPass"; }
    bool enabled(const RenderData&) const override { return true; }

protected:
    void prepare(PassContext& ctx) override;
    void draw(PassContext& ctx, const MeshDraw& mesh) override;

private:
    void upload_scene(PassContext& ctx);

    rhi::Device& device_;
    std::shared_ptr<rhi::Buffer> camera_buf_;    // binding 0: CameraBlock
    std::shared_ptr<rhi::Buffer> scene_buf_;     // binding 1: SceneBlock
    std::shared_ptr<rhi::Buffer> per_draw_buf_;  // binding 2: PerDrawBlock
};

} // namespace vulchovy::render
