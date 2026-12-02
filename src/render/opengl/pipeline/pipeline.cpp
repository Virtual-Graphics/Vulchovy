#include "render/opengl/pipeline/pipeline.h"


#include "rhi/opengl/command.h"
#include "rhi/opengl/debug.h"
#include "render/opengl/pipeline/forward_pass.h"
#include "render/opengl/pipeline/shadow_pass.h"
#include "render/opengl/pipeline/sprite_pass.h"
#include "render/render_data.h"

namespace vulchovy::render {

Pipeline::Pipeline() {
    passes_.push_back(std::make_unique<ShadowPass>());
    passes_.push_back(std::make_unique<ForwardPass>());
    passes_.push_back(std::make_unique<SpritePass>());
}

void Pipeline::render(const RenderData& data, rhi::gl::OpenGLRenderTarget* target,
        const std::vector<DrawItem>& items) {
    PassContext ctx{ .data_ = data, .target_ = target, .viewport_ = rhi::gl::Command::viewport() };

    for (const auto& pass: passes_) {
        if (!pass->enabled(data)) {
            continue;
        }

        rhi::gl::DebugScope scope(pass->name());
        pass->prepare(ctx);
        for (const DrawItem& item: items) {
            pass->draw(ctx, item);
        }
        pass->finish(ctx);
    }
}

} // namespace vulchovy::render
