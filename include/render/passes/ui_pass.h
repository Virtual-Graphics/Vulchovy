#pragma once

#include "render/passes/pass.h"

#include <array>
#include <cstdint>
#include <memory>

namespace vulchovy::rhi {
class Device;
} // namespace vulchovy::rhi

namespace vulchovy::render {

class UIPass final : public Pass {
public:
    static constexpr std::uint32_t kMaxQuadsPerBatch = 4096;
    static constexpr std::uint32_t kMaxTextureSlots  = 16;

    explicit UIPass(rhi::Device& device);
    ~UIPass() override = default;

    const char* name() const override { return "UIPass"; }

    void add_to_graph(fg::FrameGraph& graph, fg::Blackboard& blackboard,
                      const std::shared_ptr<const ResolvedScene>& scene) override;

    void add_to_graph(fg::FrameGraph& graph, const std::shared_ptr<const ResolvedScene>& scene,
                      fg::ImageHandle target_color, std::uint32_t width, std::uint32_t height);

private:
    static constexpr std::uint32_t kBufferSlots = 3;

    std::array<std::shared_ptr<rhi::Buffer>, kBufferSlots> vertex_buffers_;
    std::uint32_t                                          buffer_slot_ = 0;
    std::shared_ptr<rhi::Buffer>                           quad_indices_;
    std::unique_ptr<Texture>                               white_texture_;
};

} // namespace vulchovy::render
