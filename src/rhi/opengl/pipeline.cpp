#include "rhi/opengl/pipeline.h"

#include "rhi/log.h"
#include "rhi/opengl/compare_func.h"
#include "rhi/opengl/shader.h"

#include <stdexcept>

namespace vulchovy::rhi::gl {

namespace {

CompareFunc map_compare(rhi::CompareOp op) {
    // rhi::CompareOp and gl::CompareFunc share the same ordinal sequence.
    return static_cast<CompareFunc>(static_cast<int>(op));
}

PipelineState::BlendFactor map_blend_factor(rhi::BlendFactor f) {
    return static_cast<PipelineState::BlendFactor>(static_cast<int>(f));
}

PipelineState::BlendEquation map_blend_eq(rhi::BlendEquation eq) {
    return static_cast<PipelineState::BlendEquation>(static_cast<int>(eq));
}

} // namespace

PipelineState::Spec GraphicsPipeline::to_gl_state(const rhi::GraphicsPipelineDesc& desc) {
    PipelineState::Spec s;

    s.depth_test  = desc.depth.test;
    s.depth_write = desc.depth.write;
    s.depth_func  = map_compare(desc.depth.func);

    s.cull = desc.cull_mode != rhi::CullMode::None;
    if (s.cull) {
        s.cull_face = desc.cull_mode == rhi::CullMode::Front
                          ? PipelineState::CullFace::Front
                          : PipelineState::CullFace::Back;
    }
    s.front_face = desc.front_face == rhi::FrontFace::CW
                       ? PipelineState::FrontFace::CW
                       : PipelineState::FrontFace::CCW;

    s.blend     = desc.blend.enabled;
    s.src_rgb   = map_blend_factor(desc.blend.src_color);
    s.dst_rgb   = map_blend_factor(desc.blend.dst_color);
    s.src_alpha = map_blend_factor(desc.blend.src_alpha);
    s.dst_alpha = map_blend_factor(desc.blend.dst_alpha);
    s.blend_eq_rgb   = map_blend_eq(desc.blend.eq_color);
    s.blend_eq_alpha = map_blend_eq(desc.blend.eq_alpha);

    s.polygon_offset        = desc.polygon_offset.enabled;
    s.polygon_offset_factor = desc.polygon_offset.factor;
    s.polygon_offset_units  = desc.polygon_offset.units;

    return s;
}

GraphicsPipeline::GraphicsPipeline(const rhi::Device& /*device*/,
                                   const rhi::GraphicsPipelineDesc& desc)
    : desc_(desc), state_(to_gl_state(desc))
{
    if (!desc.vertex_shader.glsl || !desc.fragment_shader.glsl) {
        throw std::invalid_argument("GraphicsPipelineDesc requires GLSL vertex and fragment sources");
    }
    if (!desc_.debug_name.empty()) {
        rhi::log::debug("Compiling pipeline '{}'", desc_.debug_name);
    }

    Shader vert(Shader::Type::Vertex,   desc.vertex_shader.glsl);
    Shader frag(Shader::Type::Fragment, desc.fragment_shader.glsl);
    program_.attach(vert);
    program_.attach(frag);
    program_.link();
}

GraphicsPipeline& require_opengl_graphics_pipeline(rhi::GraphicsPipeline& pipeline) {
    auto* p = dynamic_cast<GraphicsPipeline*>(&pipeline);
    if (!p) throw std::invalid_argument("GraphicsPipeline does not use the OpenGL backend");
    return *p;
}

ComputePipeline::ComputePipeline(const rhi::Device& /*device*/,
                                 const rhi::ComputePipelineDesc& desc)
    : desc_(desc) {
    if (!desc.compute_shader.glsl) {
        throw std::invalid_argument("ComputePipelineDesc requires a GLSL compute shader source");
    }
    if (!desc_.debug_name.empty()) {
        rhi::log::debug("Compiling compute pipeline '{}'", desc_.debug_name);
    }

    Shader comp(Shader::Type::Compute, desc.compute_shader.glsl);
    program_.attach(comp);
    program_.link();
}

ComputePipeline& require_opengl_compute_pipeline(rhi::ComputePipeline& pipeline) {
    auto* p = dynamic_cast<ComputePipeline*>(&pipeline);
    if (!p) throw std::invalid_argument("ComputePipeline does not use the OpenGL backend");
    return *p;
}

} // namespace vulchovy::rhi::gl
