#pragma once

#include "render/pipeline/pass.h"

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
    void push_scene(PassContext& ctx);
};

} // namespace vulchovy::render
