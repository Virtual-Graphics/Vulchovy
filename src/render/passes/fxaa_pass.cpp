#include "render/passes/fxaa_pass.h"

#include "render/shaders/embedded_shaders.h"

namespace vulchovy::render {
namespace {

struct alignas(16) FXAAUBO {
    glm::vec4 inv_resolution; // xy = 1.0 / width, 1.0 / height
};

constexpr std::uint32_t kUboBinding   = 0;
constexpr std::uint32_t kLdrColorSlot = 0;

} // namespace

FXAAPass::FXAAPass(rhi::Device& device) {
    pipeline_desc_.topology = rhi::PrimitiveTopology::Triangles;
    pipeline_desc_.depth    = { .test = false, .write = false };
    set_shaders(shaders::fullscreen_vert, shaders::fxaa_frag);

    sampler_ = device.create_sampler({
        .min_filter = rhi::Filter::Linear,
        .mag_filter = rhi::Filter::Linear,
        .address_u  = rhi::AddressMode::ClampToEdge,
        .address_v  = rhi::AddressMode::ClampToEdge,
        .address_w  = rhi::AddressMode::ClampToEdge,
    });
}

void FXAAPass::add_to_graph(fg::FrameGraph& graph, fg::ImageHandle ldr_color, fg::ImageHandle output_color,
                            std::uint32_t width, std::uint32_t height) {
    if (!ldr_color || !output_color || width == 0 || height == 0) return;

    struct PassData {
        fg::ImageHandle ldr_color;
    };

    graph.add_graphics_pass<PassData>(name(),
        [&](fg::GraphicsBuilder& builder, PassData& data) {
            data.ldr_color = builder.read(ldr_color, rhi::ResourceUsage::FragmentShaderRead);
            builder.write_color(0, output_color, { .load = rhi::LoadOp::DontCare });
        },
        [this, width, height](const PassData& data, const fg::Resources& res, RenderContext& ctx) {
            auto& cmd = ctx.commands();
            cmd.bind_pipeline(get_or_create_pipeline(ctx.device(), res.attachment_formats()));
            cmd.bind_sampled_image(kLdrColorSlot, res.sampled_view(data.ldr_color), *sampler_);
            ctx.push_uniform(kUboBinding, FXAAUBO{
                { 1.0f / static_cast<float>(width), 1.0f / static_cast<float>(height), 0.0f, 0.0f },
            });
            cmd.draw(3);
        });
}

} // namespace vulchovy::render
