#pragma once

#include "rhi/opengl/pipeline_state.h"
#include "rhi/opengl/program.h"
#include "rhi/pipeline.h"

namespace vulchovy::rhi::gl {

// Compiles the GLSL sources, links the program, and stores the fixed-function
// state. The command buffer applies both at bind_pipeline / replay time.
class GraphicsPipeline final : public rhi::GraphicsPipeline {
public:
    GraphicsPipeline(const rhi::Device& device, const rhi::GraphicsPipelineDesc& desc);

    const rhi::GraphicsPipelineDesc& desc() const noexcept override { return desc_; }

    Program& program() const noexcept { return program_; }
    const PipelineState& state() const noexcept { return state_; }

private:
    static PipelineState::Spec to_gl_state(const rhi::GraphicsPipelineDesc& desc);

    rhi::GraphicsPipelineDesc desc_;
    mutable Program program_;
    PipelineState state_;
};

GraphicsPipeline& require_opengl_graphics_pipeline(rhi::GraphicsPipeline& pipeline);

class ComputePipeline final : public rhi::ComputePipeline {
public:
    ComputePipeline(const rhi::Device& device, const rhi::ComputePipelineDesc& desc);

    const rhi::ComputePipelineDesc& desc() const noexcept override { return desc_; }
    Program& program() const noexcept { return program_; }

private:
    rhi::ComputePipelineDesc desc_;
    mutable Program program_;
};

ComputePipeline& require_opengl_compute_pipeline(rhi::ComputePipeline& pipeline);

} // namespace vulchovy::rhi::gl
