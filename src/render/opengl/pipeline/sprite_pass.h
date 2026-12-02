#pragma once
#include "rhi/opengl/index_buffer.h"
#include "rhi/opengl/texture.h"
#include "rhi/opengl/uniform_buffer.h"
#include "rhi/opengl/vertex_array.h"
#include "rhi/opengl/vertex_buffer.h"
#include "render/opengl/pipeline/pass.h"

#include <memory>

namespace vulchovy::render {

class SpritePass : public Pass {
public:
    SpritePass();

    const char* name() const override { return "SpritePass"; }
    bool enabled(const RenderData& data) const override;

    void prepare(PassContext& ctx) override;
    void draw(PassContext& ctx, const DrawItem& item) override;
    void finish(PassContext& ctx) override;

private:
    rhi::gl::UniformBuffer camera_ubo_;
    rhi::gl::VertexBuffer quad_vertices_;
    rhi::gl::IndexBuffer quad_indices_;
    rhi::gl::VertexArray quad_vertex_array_;
    std::unique_ptr<rhi::gl::Texture> white_texture_;
};

} // namespace vulchovy::render
