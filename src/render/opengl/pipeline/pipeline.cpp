#include "render/opengl/pipeline/pipeline.h"


#include "gfx/opengl/command.h"
#include "gfx/opengl/debug.h"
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

void Pipeline::render(const RenderData& data, gfx::OpenGLRenderTarget* target,
        const std::vector<DrawItem>& items) {
    PassContext ctx{ .data_ = data, .target_ = target, .viewport_ = gfx::Command::viewport() };

    for (const auto& pass: passes_) {
        if (!pass->enabled(data)) {
            continue;
        }

        gfx::DebugScope scope(pass->name());
        pass->prepare(ctx);
        for (const DrawItem& item: items) {
            pass->draw(ctx, item);
        }
        pass->finish(ctx);
    }
}

} // namespace vulchovy::render
