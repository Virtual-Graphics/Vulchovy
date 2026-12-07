#include "render/passes/bloom_pass.h"

#include "render/shaders/embedded_shaders.h"

#include <algorithm>
#include <bit>

namespace vulchovy::render {
namespace {

struct alignas(16) BloomParamsUBO {
    glm::vec4 texel_size_and_params; // xy = 1 / src_size, z = threshold, w = knee
};

constexpr std::uint32_t kUboBinding = 0;
constexpr std::uint32_t kSourceSlot = 0;
constexpr std::uint32_t kMaxBloomMips = 5;

} // namespace

BloomPass::Stage::Stage(const char* name, const char* frag_shader, bool additive_blend) : name_(name) {
    pipeline_desc_.topology = rhi::PrimitiveTopology::Triangles;
    pipeline_desc_.depth    = { .test = false, .write = false };
    if (additive_blend) {
        pipeline_desc_.blend = {
            .enabled   = true,
            .src_color = rhi::BlendFactor::One,
            .dst_color = rhi::BlendFactor::One,
            .src_alpha = rhi::BlendFactor::One,
            .dst_alpha = rhi::BlendFactor::One,
        };
    }
    set_shaders(shaders::fullscreen_vert, frag_shader);
}

BloomPass::BloomPass(rhi::Device& device)
    : prefilter_stage_("BloomPrefilter", shaders::bloom_prefilter_frag, false),
      downsample_stage_("BloomDownsample", shaders::bloom_downsample_frag, false),
      upsample_stage_("BloomUpsample", shaders::bloom_upsample_frag, true) {
    sampler_ = device.create_sampler({
        .min_filter = rhi::Filter::Linear,
        .mag_filter = rhi::Filter::Linear,
        .address_u  = rhi::AddressMode::ClampToEdge,
        .address_v  = rhi::AddressMode::ClampToEdge,
        .address_w  = rhi::AddressMode::ClampToEdge,
    });
}

fg::ImageHandle BloomPass::add_to_graph(fg::FrameGraph& graph, fg::ImageHandle hdr_color,
                                        std::uint32_t width, std::uint32_t height,
                                        float threshold) {
    if (!hdr_color || width == 0 || height == 0) return {};

    const std::uint32_t bloom_w = std::max(1u, width / 2);
    const std::uint32_t bloom_h = std::max(1u, height / 2);
    const std::uint32_t max_mips = static_cast<std::uint32_t>(std::bit_width(std::max(bloom_w, bloom_h)));
    const std::uint32_t mip_levels = std::clamp(max_mips, 1u, kMaxBloomMips);

    struct PrefilterData {
        fg::ImageHandle source;
        fg::ImageHandle bloom_chain;
    };

    const auto& prefilter = graph.add_graphics_pass<PrefilterData>("BloomPrefilter",
        [&](fg::GraphicsBuilder& builder, PrefilterData& data) {
            data.source = builder.read(hdr_color, rhi::ResourceUsage::FragmentShaderRead);
            data.bloom_chain = builder.create_image("BloomChain", {
                .format     = rhi::ImageFormat::RGBA16Float,
                .extent     = { bloom_w, bloom_h, 1 },
                .mip_levels = mip_levels,
            });
            builder.write_color(0, data.bloom_chain, { .load = rhi::LoadOp::DontCare }, rhi::subresource_mip(0));
        },
        [this, width, height, threshold](const PrefilterData& data, const fg::Resources& res, RenderContext& ctx) {
            auto& cmd = ctx.commands();
            cmd.bind_pipeline(prefilter_stage_.pipeline(ctx.device(), res.attachment_formats()));
            cmd.bind_sampled_image(kSourceSlot, res.sampled_view(data.source), *sampler_);
            const float knee = std::max(threshold * 0.15f, 0.02f);
            ctx.push_uniform(kUboBinding, BloomParamsUBO{
                { 1.0f / static_cast<float>(width), 1.0f / static_cast<float>(height), threshold, knee },
            });
            cmd.draw(3);
        });

    const fg::ImageHandle bloom_chain = prefilter.bloom_chain;

    struct MipPassData {
        fg::ImageHandle chain;
    };

    // Downsample mip i-1 -> mip i
    for (std::uint32_t mip = 1; mip < mip_levels; ++mip) {
        const std::uint32_t src_mip = mip - 1;
        const std::uint32_t src_w   = std::max(1u, bloom_w >> src_mip);
        const std::uint32_t src_h   = std::max(1u, bloom_h >> src_mip);
        graph.add_graphics_pass<MipPassData>("BloomDownsample",
            [&](fg::GraphicsBuilder& builder, MipPassData& data) {
                data.chain = builder.read(bloom_chain, rhi::ResourceUsage::FragmentShaderRead,
                                          rhi::subresource_mip(src_mip));
                builder.write_color(0, bloom_chain, { .load = rhi::LoadOp::DontCare },
                                    rhi::subresource_mip(mip));
            },
            [this, src_mip, src_w, src_h](const MipPassData& data, const fg::Resources& res, RenderContext& ctx) {
                auto& cmd = ctx.commands();
                cmd.bind_pipeline(downsample_stage_.pipeline(ctx.device(), res.attachment_formats()));
                cmd.bind_sampled_image(kSourceSlot, res.sampled_view(data.chain, rhi::subresource_mip(src_mip)), *sampler_);
                ctx.push_uniform(kUboBinding, BloomParamsUBO{
                    { 1.0f / static_cast<float>(src_w), 1.0f / static_cast<float>(src_h), 0.0f, 0.0f },
                });
                cmd.draw(3);
            });
    }

    // Upsample mip i+1 -> mip i (additive)
    for (std::int32_t mip = static_cast<std::int32_t>(mip_levels) - 2; mip >= 0; --mip) {
        const std::uint32_t dst_mip = static_cast<std::uint32_t>(mip);
        const std::uint32_t src_mip = dst_mip + 1;
        const std::uint32_t src_w   = std::max(1u, bloom_w >> src_mip);
        const std::uint32_t src_h   = std::max(1u, bloom_h >> src_mip);
        graph.add_graphics_pass<MipPassData>("BloomUpsample",
            [&](fg::GraphicsBuilder& builder, MipPassData& data) {
                data.chain = builder.read(bloom_chain, rhi::ResourceUsage::FragmentShaderRead,
                                          rhi::subresource_mip(src_mip));
                builder.write_color(0, bloom_chain, { .load = rhi::LoadOp::Load },
                                    rhi::subresource_mip(dst_mip));
            },
            [this, src_mip, src_w, src_h](const MipPassData& data, const fg::Resources& res, RenderContext& ctx) {
                auto& cmd = ctx.commands();
                cmd.bind_pipeline(upsample_stage_.pipeline(ctx.device(), res.attachment_formats()));
                cmd.bind_sampled_image(kSourceSlot, res.sampled_view(data.chain, rhi::subresource_mip(src_mip)), *sampler_);
                ctx.push_uniform(kUboBinding, BloomParamsUBO{
                    { 1.0f / static_cast<float>(src_w), 1.0f / static_cast<float>(src_h), 0.0f, 0.0f },
                });
                cmd.draw(3);
            });
    }

    return bloom_chain;
}

} // namespace vulchovy::render
