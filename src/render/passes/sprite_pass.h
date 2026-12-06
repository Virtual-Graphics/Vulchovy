#pragma once

#include "render/passes/pass.h"

#include <memory>

namespace vulchovy::rhi {
class Device;
} // namespace vulchovy::rhi

namespace vulchovy::render {

class SpritePass final : public Pass {
public:
    explicit SpritePass(rhi::Device& device);
    ~SpritePass() override = default;

    const char* name() const override { return "SpritePass"; }
    void add_to_graph(fg::FrameGraph& graph, fg::Blackboard& blackboard,
                      const std::shared_ptr<const ResolvedScene>& scene) override;

private:
    std::shared_ptr<rhi::Buffer> quad_vertices_;
    std::shared_ptr<rhi::Buffer> quad_indices_;
    std::unique_ptr<Texture>     white_texture_;
};

} // namespace vulchovy::render
