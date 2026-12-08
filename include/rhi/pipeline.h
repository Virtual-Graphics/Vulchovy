#pragma once

#include "rhi/rendering_info.h"
#include "rhi/sampler.h"
#include "rhi/vertex_layout.h"

#include <string>

namespace vulchovy::rhi {

// Shader sources for a graphics pipeline stage.
// For the OpenGL backend, only glsl is used. Future backends (Vulkan, D3D12)
// will add SPIR-V / DXIL fields to this struct.
struct ShaderSource {
    const char* glsl = nullptr;
};

enum class PrimitiveTopology { Triangles, TriangleStrip, Lines, Points };

enum class CullMode  { None, Front, Back };
enum class FrontFace { CCW, CW };

enum class BlendFactor {
    Zero,
    One,
    SrcColor,
    OneMinusSrcColor,
    DstColor,
    OneMinusDstColor,
    SrcAlpha,
    OneMinusSrcAlpha,
    DstAlpha,
    OneMinusDstAlpha,
    SrcAlphaSaturate,
};

enum class BlendEquation { Add, Subtract, ReverseSubtract, Min, Max };

struct BlendState {
    bool enabled = false;
    BlendFactor src_color    = BlendFactor::One;
    BlendFactor dst_color    = BlendFactor::Zero;
    BlendFactor src_alpha    = BlendFactor::One;
    BlendFactor dst_alpha    = BlendFactor::Zero;
    BlendEquation eq_color   = BlendEquation::Add;
    BlendEquation eq_alpha   = BlendEquation::Add;
};

struct DepthState {
    bool test  = false;
    bool write = true;
    CompareOp func = CompareOp::Less;
};

struct PolygonOffset {
    bool  enabled = false;
    float factor  = 0.0f;
    float units   = 0.0f;
};

struct GraphicsPipelineDesc {
    ShaderSource vertex_shader;
    ShaderSource fragment_shader;
    VertexLayout vertex_layout;
    PrimitiveTopology topology   = PrimitiveTopology::Triangles;
    CullMode      cull_mode      = CullMode::None;
    FrontFace     front_face     = FrontFace::CCW;
    DepthState    depth;
    BlendState    blend;
    PolygonOffset     polygon_offset;
    AttachmentFormats attachment_formats;
    std::string       debug_name;
};

class GraphicsPipeline {
public:
    virtual ~GraphicsPipeline() = default;
    virtual const GraphicsPipelineDesc& desc() const noexcept = 0;

protected:
    GraphicsPipeline() = default;
    GraphicsPipeline(const GraphicsPipeline&) = delete;
    GraphicsPipeline& operator=(const GraphicsPipeline&) = delete;
};

struct ComputePipelineDesc {
    ShaderSource compute_shader;
    std::string  debug_name;
};

class ComputePipeline {
public:
    virtual ~ComputePipeline() = default;
    virtual const ComputePipelineDesc& desc() const noexcept = 0;

protected:
    ComputePipeline() = default;
    ComputePipeline(const ComputePipeline&) = delete;
    ComputePipeline& operator=(const ComputePipeline&) = delete;
};

} // namespace vulchovy::rhi
