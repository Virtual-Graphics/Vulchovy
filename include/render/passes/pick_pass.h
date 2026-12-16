#pragma once

#include "render/passes/pass.h"
#include "rhi/buffer.h"

#include <cstdint>
#include <memory>

namespace vulchovy::render {

struct PickRequest {
    std::uint32_t x = 0;
    std::uint32_t y = 0;
};

class PickPass final {
public:
    explicit PickPass(rhi::Device& device);

    const char* name() const { return "PickPass"; }
    void add_to_graph(fg::FrameGraph& graph, fg::Blackboard& blackboard,
                      const std::shared_ptr<const ResolvedScene>& scene,
                      const PickRequest& request);

    std::uint32_t read_result() const;

private:
    class MeshStage final : public Pass {
    public:
        MeshStage();
        const char* name() const override { return "PickMeshStage"; }
        void add_to_graph(fg::FrameGraph&, fg::Blackboard&,
                          const std::shared_ptr<const ResolvedScene>&) override {}
        rhi::GraphicsPipeline& pipeline(rhi::Device& device, const rhi::AttachmentFormats& formats,
                                        rhi::CullMode cull_mode) {
            return get_or_create_pipeline(device, formats, cull_mode);
        }
        static void draw(rhi::CommandBuffer& cmd, const MeshGPU& mesh,
                         std::uint32_t index_offset, std::uint32_t index_count) {
            draw_mesh(cmd, mesh, index_offset, index_count);
        }
    };

    class SpriteStage final : public Pass {
    public:
        SpriteStage();
        const char* name() const override { return "PickSpriteStage"; }
        void add_to_graph(fg::FrameGraph&, fg::Blackboard&,
                          const std::shared_ptr<const ResolvedScene>&) override {}
        rhi::GraphicsPipeline& pipeline(rhi::Device& device, const rhi::AttachmentFormats& formats) {
            return get_or_create_pipeline(device, formats);
        }
    };

    MeshStage                    mesh_stage_;
    SpriteStage                  sprite_stage_;
    std::shared_ptr<rhi::Buffer> quad_vertices_;
    std::shared_ptr<rhi::Buffer> quad_indices_;
    std::unique_ptr<Texture>     white_texture_;
    std::shared_ptr<rhi::Buffer> readback_buffer_;
};

} // namespace vulchovy::render
