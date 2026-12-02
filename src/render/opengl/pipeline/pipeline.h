#pragma once
#include "render/opengl/pipeline/pass.h"
#include <memory>
#include <vector>

namespace vulchovy::rhi::gl {
class OpenGLRenderTarget;
} // namespace vulchovy::rhi::gl

namespace vulchovy::render {

struct RenderData;

// Owns the ordered passes. Passes run in creation order, so adding a pass is
// just one more make_unique + push_back in the constructor.
class Pipeline {
public:
    Pipeline();

    void render(const RenderData& data, rhi::gl::OpenGLRenderTarget* target, const std::vector<DrawItem>& items);

private:
    std::vector<std::unique_ptr<Pass>> passes_;
};

} // namespace vulchovy::render
