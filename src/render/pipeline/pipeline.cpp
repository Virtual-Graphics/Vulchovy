#include "render/pipeline/pipeline.h"

#include "rhi/device.h"
#include "render/pipeline/forward_pass.h"
#include "render/pipeline/shadow_pass.h"
#include "render/pipeline/sprite_pass.h"
#include "render/render_data.h"

namespace vulchovy::render {

Pipeline::Pipeline(rhi::Device& device) : device_(device) {
    passes_.push_back(std::make_unique<ShadowPass>(device));
    passes_.push_back(std::make_unique<ForwardPass>(device));
    passes_.push_back(std::make_unique<SpritePass>(device));
}

void Pipeline::render(const RenderData& data, const RenderAttachments* attachments,
                      std::uint32_t width, std::uint32_t height,
                      const std::vector<DrawItem>& items) {
    auto commands = device_.create_command_buffer();
    PassContext ctx{ .data_         = data,
                     .commands_     = *commands,
                     .attachments_  = attachments,
                     .output_width_ = width,
                     .output_height_= height };

    commands->begin();
    for (const auto& pass : passes_) {
        if (!pass->enabled(data)) {
            continue;
        }

        pass->prepare(ctx);
        for (const DrawItem& item : items) {
            pass->draw(ctx, item);
        }
        pass->finish(ctx);
    }
    commands->end();
    device_.submit(*commands);
}

} // namespace vulchovy::render
