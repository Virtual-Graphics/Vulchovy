#pragma once

#include "render/camera.h"
#include "render/passes/pass.h"
#include "render/render_data.h"
#include "rhi/buffer.h"

#include <array>
#include <cstddef>
#include <memory>

namespace vulchovy::render {

class DebugPass final {
public:
    explicit DebugPass(rhi::Device& device);

    const char* name() const { return "DebugPass"; }
    void add_to_graph(fg::FrameGraph& graph, fg::Blackboard& blackboard,
                      const CameraData& camera, const DebugDrawData& debug_data);

private:
    class LineStage final : public Pass {
    public:
        explicit LineStage(bool depth_tested);
        const char* name() const override { return depth_tested_ ? "DebugLineDepthStage" : "DebugLineOverlayStage"; }
        void add_to_graph(fg::FrameGraph&, fg::Blackboard&,
                          const std::shared_ptr<const ResolvedScene>&) override {}
        rhi::GraphicsPipeline& pipeline(rhi::Device& device, const rhi::AttachmentFormats& formats) {
            return get_or_create_pipeline(device, formats);
        }

    private:
        bool depth_tested_;
    };

    static constexpr std::size_t kBufferSlots = 2;

    LineStage line_depth_stage_{ true };
    LineStage line_overlay_stage_{ false };
    std::array<std::shared_ptr<rhi::Buffer>, kBufferSlots> line_vbs_;
    std::size_t buffer_slot_ = 0;
};

} // namespace vulchovy::render
