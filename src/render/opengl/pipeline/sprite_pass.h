#pragma once
#include "gfx/opengl/index_buffer.h"
#include "gfx/opengl/texture.h"
#include "gfx/opengl/uniform_buffer.h"
#include "gfx/opengl/vertex_array.h"
#include "gfx/opengl/vertex_buffer.h"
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
    gfx::UniformBuffer camera_ubo_;
    gfx::VertexBuffer quad_vertices_;
    gfx::IndexBuffer quad_indices_;
    gfx::VertexArray quad_vertex_array_;
    std::unique_ptr<gfx::Texture> white_texture_;
};

} // namespace vulchovy::render
