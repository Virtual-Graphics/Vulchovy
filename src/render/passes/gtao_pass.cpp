#include "render/passes/gtao_pass.h"

#include "render/shaders/embedded_shaders.h"
#include "rhi/device.h"

#include <glm/gtc/matrix_inverse.hpp>

namespace vulchovy::render {
namespace {

struct alignas(16) GTAOUBO {
    glm::mat4 inv_proj;
    glm::mat4 view;
    glm::vec4 params; // x = width, y = height, z = radius, w = intensity
    glm::vec4 extra;  // x = proj_11, y = frame_index, z = slice_count, w = steps_per_slice
};

struct alignas(16) GTAODenoiseUBO {
    glm::mat4 inv_proj;
    glm::vec4 params; // xy = 1.0 / width, 1.0 / height, z = temporal_valid, w = temporal_alpha
};

constexpr std::uint32_t kUboBinding    = 0;
constexpr float         kTemporalAlpha = 0.2f;

} // namespace

GTAOPass::DenoisePass::DenoisePass() {
    pipeline_desc_.topology = rhi::PrimitiveTopology::Triangles;
    pipeline_desc_.depth    = { .test = false, .write = false };
    set_shaders(shaders::fullscreen_vert, shaders::gtao_denoise_frag);
}

GTAOPass::GTAOPass(rhi::Device& device) : device_(device) {
    pipeline_desc_.topology = rhi::PrimitiveTopology::Triangles;
    pipeline_desc_.depth    = { .test = false, .write = false };
    set_shaders(shaders::fullscreen_vert, shaders::gtao_frag);

    linear_sampler_ = device_.create_sampler({
        .min_filter = rhi::Filter::Linear,
        .mag_filter = rhi::Filter::Linear,
        .address_u  = rhi::AddressMode::ClampToEdge,
        .address_v  = rhi::AddressMode::ClampToEdge,
        .address_w  = rhi::AddressMode::ClampToEdge,
    });

    nearest_sampler_ = device_.create_sampler({
        .min_filter = rhi::Filter::Nearest,
        .mag_filter = rhi::Filter::Nearest,
        .address_u  = rhi::AddressMode::ClampToEdge,
        .address_v  = rhi::AddressMode::ClampToEdge,
        .address_w  = rhi::AddressMode::ClampToEdge,
    });
}

void GTAOPass::ensure_history(std::uint32_t width, std::uint32_t height) {
    if (history_images_[0] && history_images_[1] && width_ == width && height_ == height) {
        return;
    }
    const rhi::ImageDesc desc{
        .format     = rhi::ImageFormat::R8UNorm,
        .extent     = { width, height, 1 },
        .mip_levels = 1,
        .usage      = rhi::ImageUsage::Sampled | rhi::ImageUsage::ColorAttachment,
        .debug_name = "GTAOHistory",
    };
    history_images_[0] = device_.create_image(desc);
    history_images_[1] = device_.create_image(desc);
    width_             = width;
    height_            = height;
    write_index_       = 0;
    history_valid_     = false;
}

fg::ImageHandle GTAOPass::add_to_graph(fg::FrameGraph& graph, fg::ImageHandle depth, fg::ImageHandle normal,
                                       fg::ImageHandle velocity, std::uint32_t width, std::uint32_t height,
                                       const glm::mat4& proj, const glm::mat4& view,
                                       float radius, float intensity, std::uint64_t frame_index,
                                       bool use_temporal, bool temporal_valid_hint) {
    if (!depth || !normal || width == 0 || height == 0) {
        return {};
    }

    const glm::mat4 inv_proj = glm::inverse(proj);
    const float proj_11      = proj[1][1];
    const float slices       = use_temporal ? 2.0f : 3.0f;
    const float steps        = use_temporal ? 6.0f : 8.0f;

    fg::ImageHandle raw_ao{};
    struct RawPassData {
        fg::ImageHandle depth;
        fg::ImageHandle normal;
    };
    graph.add_graphics_pass<RawPassData>(name(),
        [&](fg::GraphicsBuilder& builder, RawPassData& data) {
            data.depth  = builder.read(depth,  rhi::ResourceUsage::FragmentShaderRead);
            data.normal = builder.read(normal, rhi::ResourceUsage::FragmentShaderRead);
            raw_ao = builder.create_image("GTAORaw", {
                .format = rhi::ImageFormat::R8UNorm,
                .extent = { width, height, 1 },
            });
            builder.write_color(0, raw_ao, { .load = rhi::LoadOp::DontCare });
        },
        [this, width, height, inv_proj, view, radius, intensity, proj_11, frame_index, slices, steps](
            const RawPassData& data, const fg::Resources& res, RenderContext& ctx) {
            auto& cmd = ctx.commands();
            cmd.bind_pipeline(get_or_create_pipeline(ctx.device(), res.attachment_formats()));
            cmd.bind_sampled_image(0, res.sampled_view(data.depth),  *nearest_sampler_);
            cmd.bind_sampled_image(1, res.sampled_view(data.normal), *nearest_sampler_);
            ctx.push_uniform(kUboBinding, GTAOUBO{
                .inv_proj = inv_proj,
                .view     = view,
                .params   = { static_cast<float>(width), static_cast<float>(height), radius, intensity },
                .extra    = { proj_11, static_cast<float>(frame_index % 64u), slices, steps },
            });
            cmd.draw(3);
        });

    const bool temporal_active = use_temporal && static_cast<bool>(velocity);
    ensure_history(width, height);
    const bool temporal_valid = temporal_active && history_valid_ && temporal_valid_hint;
    const auto read_index     = 1u - write_index_;
    const auto write_index    = write_index_;

    const fg::ImageHandle history_read = graph.import_image(
        "GTAOHistoryRead", history_images_[read_index],
        temporal_valid ? rhi::ResourceUsage::FragmentShaderRead : rhi::ResourceUsage::Undefined,
        rhi::ResourceUsage::FragmentShaderRead);
    const fg::ImageHandle output_ao = graph.import_image(
        "GTAOHistoryWrite", history_images_[write_index],
        rhi::ResourceUsage::Undefined,
        rhi::ResourceUsage::FragmentShaderRead);

    struct DenoisePassData {
        fg::ImageHandle raw_ao;
        fg::ImageHandle depth;
        fg::ImageHandle normal;
        fg::ImageHandle velocity;
        fg::ImageHandle history_read;
    };
    graph.add_graphics_pass<DenoisePassData>(denoise_pass_.name(),
        [&](fg::GraphicsBuilder& builder, DenoisePassData& data) {
            data.raw_ao       = builder.read(raw_ao,       rhi::ResourceUsage::FragmentShaderRead);
            data.depth        = builder.read(depth,        rhi::ResourceUsage::FragmentShaderRead);
            data.normal       = builder.read(normal,       rhi::ResourceUsage::FragmentShaderRead);
            data.velocity     = temporal_active ? builder.read(velocity, rhi::ResourceUsage::FragmentShaderRead) : fg::ImageHandle{};
            data.history_read = builder.read(history_read, rhi::ResourceUsage::FragmentShaderRead);
            builder.write_color(0, output_ao, { .load = rhi::LoadOp::DontCare });
        },
        [this, width, height, inv_proj, temporal_valid](const DenoisePassData& data, const fg::Resources& res, RenderContext& ctx) {
            auto& cmd = ctx.commands();
            cmd.bind_pipeline(denoise_pass_.get_or_create_pipeline(ctx.device(), res.attachment_formats()));
            cmd.bind_sampled_image(0, res.sampled_view(data.raw_ao),       *nearest_sampler_);
            cmd.bind_sampled_image(1, res.sampled_view(data.depth),        *nearest_sampler_);
            cmd.bind_sampled_image(2, res.sampled_view(data.normal),       *nearest_sampler_);
            if (data.velocity) {
                cmd.bind_sampled_image(3, res.sampled_view(data.velocity), *nearest_sampler_);
            } else {
                cmd.bind_sampled_image(3, res.sampled_view(data.raw_ao),   *nearest_sampler_);
            }
            cmd.bind_sampled_image(4, res.sampled_view(data.history_read), *linear_sampler_);
            ctx.push_uniform(kUboBinding, GTAODenoiseUBO{
                .inv_proj = inv_proj,
                .params   = { 1.0f / static_cast<float>(width), 1.0f / static_cast<float>(height),
                              temporal_valid ? 1.0f : 0.0f, kTemporalAlpha },
            });
            cmd.draw(3);
        });

    write_index_   = 1u - write_index_;
    history_valid_ = temporal_active;
    return output_ao;
}

} // namespace vulchovy::render
