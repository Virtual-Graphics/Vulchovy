#include "render/passes/tone_mapping_pass.h"

#include "render/shaders/embedded_shaders.h"

namespace vulchovy::render {
namespace {

struct alignas(16) ToneMappingUBO {
    glm::vec4 params; // x = exposure, y = bloom_intensity, z = has_bloom, w = tonemap_enabled
};

constexpr std::uint32_t kUboBinding    = 0;
constexpr std::uint32_t kHdrColorSlot  = 0;
constexpr std::uint32_t kBloomMapSlot  = 1;

} // namespace

ToneMappingPass::ToneMappingPass(rhi::Device& device) {
    pipeline_desc_.topology = rhi::PrimitiveTopology::Triangles;
    pipeline_desc_.depth    = { .test = false, .write = false };
    set_shaders(shaders::fullscreen_vert, shaders::tone_mapping_frag);

    sampler_ = device.create_sampler({
        .min_filter = rhi::Filter::Linear,
        .mag_filter = rhi::Filter::Linear,
        .address_u  = rhi::AddressMode::ClampToEdge,
        .address_v  = rhi::AddressMode::ClampToEdge,
        .address_w  = rhi::AddressMode::ClampToEdge,
    });
}

void ToneMappingPass::add_to_graph(fg::FrameGraph& graph, fg::ImageHandle hdr_color, fg::ImageHandle bloom_chain,
                                   fg::ImageHandle output_color, float exposure, float bloom_intensity,
                                   bool tonemap_enabled) {
    if (!hdr_color || !output_color) return;

    struct PassData {
        fg::ImageHandle hdr_color;
        fg::ImageHandle bloom_chain;
    };

    graph.add_graphics_pass<PassData>(name(),
        [&](fg::GraphicsBuilder& builder, PassData& data) {
            data.hdr_color = builder.read(hdr_color, rhi::ResourceUsage::FragmentShaderRead);
            if (bloom_chain) {
                data.bloom_chain = builder.read(bloom_chain, rhi::ResourceUsage::FragmentShaderRead,
                                                rhi::subresource_mip(0));
            }
            builder.write_color(0, output_color, { .load = rhi::LoadOp::DontCare });
        },
        [this, exposure, bloom_intensity, tonemap_enabled](const PassData& data, const fg::Resources& res, RenderContext& ctx) {
            auto& cmd = ctx.commands();
            cmd.bind_pipeline(get_or_create_pipeline(ctx.device(), res.attachment_formats()));
            cmd.bind_sampled_image(kHdrColorSlot, res.sampled_view(data.hdr_color), *sampler_);
            const bool has_bloom = static_cast<bool>(data.bloom_chain);
            if (has_bloom) {
                cmd.bind_sampled_image(kBloomMapSlot,
                                       res.sampled_view(data.bloom_chain, rhi::subresource_mip(0)),
                                       *sampler_);
            }
            ctx.push_uniform(kUboBinding, ToneMappingUBO{
                { exposure, bloom_intensity, has_bloom ? 1.0f : 0.0f, tonemap_enabled ? 1.0f : 0.0f },
            });
            cmd.draw(3);
        });
}

} // namespace vulchovy::render
