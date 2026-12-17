#include "render/passes/taa_pass.h"

#include "render/shaders/embedded_shaders.h"
#include "rhi/device.h"

#include <glm/gtc/matrix_inverse.hpp>

namespace vulchovy::render {
namespace {

struct alignas(16) TAAUBO {
    glm::mat4 inv_view_proj;
    glm::mat4 prev_view_proj;
    glm::vec4 params; // xy = 1.0 / width, 1.0 / height, z = history_valid, w = blend_factor
};

constexpr std::uint32_t kUboBinding      = 0;
constexpr std::uint32_t kCurrentSlot     = 0;
constexpr std::uint32_t kHistorySlot     = 1;
constexpr std::uint32_t kVelocitySlot    = 2;
constexpr std::uint32_t kDepthSlot       = 3;
constexpr float         kDefaultBlend    = 0.05f;

} // namespace

TAAPass::TAAPass(rhi::Device& device) : device_(device) {
    pipeline_desc_.topology = rhi::PrimitiveTopology::Triangles;
    pipeline_desc_.depth    = { .test = false, .write = false };
    set_shaders(shaders::fullscreen_vert, shaders::taa_frag);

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

void TAAPass::ensure_history(std::uint32_t width, std::uint32_t height) {
    if (history_images_[0] && history_images_[1] && width_ == width && height_ == height) {
        return;
    }
    const rhi::ImageDesc desc{
        .format     = rhi::ImageFormat::RGBA16Float,
        .extent     = { width, height, 1 },
        .mip_levels = 1,
        .usage      = rhi::ImageUsage::Sampled | rhi::ImageUsage::ColorAttachment,
        .debug_name = "TAAHistory",
    };
    history_images_[0] = device_.create_image(desc);
    history_images_[1] = device_.create_image(desc);
    width_             = width;
    height_            = height;
    write_index_       = 0;
    history_valid_     = false;
}

fg::ImageHandle TAAPass::add_to_graph(fg::FrameGraph& graph, fg::ImageHandle current_color,
                                      fg::ImageHandle velocity, fg::ImageHandle depth,
                                      std::uint32_t width, std::uint32_t height,
                                      const glm::mat4& unjittered_view_proj, const glm::mat4& prev_view_proj,
                                      bool history_valid_hint) {
    if (!current_color || !velocity || !depth || width == 0 || height == 0) {
        return current_color;
    }

    ensure_history(width, height);
    const bool valid       = history_valid_ && history_valid_hint;
    const auto read_index  = 1u - write_index_;
    const auto write_index = write_index_;

    const fg::ImageHandle history_read = graph.import_image(
        "TAAHistoryRead", history_images_[read_index],
        valid ? rhi::ResourceUsage::FragmentShaderRead : rhi::ResourceUsage::Undefined,
        rhi::ResourceUsage::FragmentShaderRead);
    const fg::ImageHandle history_write = graph.import_image(
        "TAAHistoryWrite", history_images_[write_index],
        rhi::ResourceUsage::Undefined,
        rhi::ResourceUsage::FragmentShaderRead);

    struct PassData {
        fg::ImageHandle current_color;
        fg::ImageHandle history_read;
        fg::ImageHandle velocity;
        fg::ImageHandle depth;
    };

    const glm::mat4 inv_view_proj = glm::inverse(unjittered_view_proj);
    graph.add_graphics_pass<PassData>(name(),
        [&](fg::GraphicsBuilder& builder, PassData& data) {
            data.current_color = builder.read(current_color, rhi::ResourceUsage::FragmentShaderRead);
            data.history_read  = builder.read(history_read,  rhi::ResourceUsage::FragmentShaderRead);
            data.velocity      = builder.read(velocity,      rhi::ResourceUsage::FragmentShaderRead);
            data.depth         = builder.read(depth,         rhi::ResourceUsage::FragmentShaderRead);
            builder.write_color(0, history_write, { .load = rhi::LoadOp::DontCare });
        },
        [this, width, height, inv_view_proj, prev_view_proj, valid](const PassData& data, const fg::Resources& res,
                                                                    RenderContext& ctx) {
            auto& cmd = ctx.commands();
            cmd.bind_pipeline(get_or_create_pipeline(ctx.device(), res.attachment_formats()));
            cmd.bind_sampled_image(kCurrentSlot,  res.sampled_view(data.current_color), *linear_sampler_);
            cmd.bind_sampled_image(kHistorySlot,  res.sampled_view(data.history_read),  *linear_sampler_);
            cmd.bind_sampled_image(kVelocitySlot, res.sampled_view(data.velocity),      *nearest_sampler_);
            cmd.bind_sampled_image(kDepthSlot,    res.sampled_view(data.depth),         *nearest_sampler_);
            ctx.push_uniform(kUboBinding, TAAUBO{
                .inv_view_proj  = inv_view_proj,
                .prev_view_proj = prev_view_proj,
                .params         = { 1.0f / static_cast<float>(width), 1.0f / static_cast<float>(height),
                                    valid ? 1.0f : 0.0f, kDefaultBlend },
            });
            cmd.draw(3);
        });

    write_index_   = 1u - write_index_;
    history_valid_ = true;
    return history_write;
}

} // namespace vulchovy::render
