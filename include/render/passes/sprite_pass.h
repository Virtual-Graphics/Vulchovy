#pragma once

#include "render/passes/pass.h"

#include <array>
#include <cstdint>
#include <memory>
#include <vector>

namespace vulchovy::rhi {
class Device;
} // namespace vulchovy::rhi

namespace vulchovy::render {

class SpritePass final : public Pass {
public:
    static constexpr std::uint32_t kMaxSpritesPerBatch = 4096;
    static constexpr std::uint32_t kMaxTextureSlots    = 16;

    explicit SpritePass(rhi::Device& device);
    ~SpritePass() override = default;

    const char* name() const override { return "SpritePass"; }
    void add_to_graph(fg::FrameGraph& graph, fg::Blackboard& blackboard,
                      const std::shared_ptr<const ResolvedScene>& scene) override;

private:
    static constexpr std::uint32_t kBufferSlots = 3;

    std::array<std::shared_ptr<rhi::Buffer>, kBufferSlots> vertex_buffers_;
    std::uint32_t                                          buffer_slot_ = 0;
    std::shared_ptr<rhi::Buffer>                           quad_indices_;
    std::unique_ptr<Texture>                               white_texture_;
    std::vector<std::uint32_t>                             visible_indices_;
};

} // namespace vulchovy::render
