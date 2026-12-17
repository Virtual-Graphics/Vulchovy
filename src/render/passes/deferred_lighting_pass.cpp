#include "render/passes/deferred_lighting_pass.h"

#include "render/render_blackboard.h"
#include "render/shaders/embedded_shaders.h"

#include <algorithm>
#include <array>
#include <cstdint>

namespace vulchovy::render {
namespace {

constexpr std::uint32_t kMaxPointLights = 64;

struct alignas(16) PointLightGPU {
    glm::vec4 position_range;
    glm::vec4 color_intensity;
};

struct alignas(16) DeferredSceneUBO {
    glm::vec4                                  view_pos;
    glm::vec4                                  view_row2;
    glm::vec4                                  ambient_color;
    glm::vec4                                  clear_color;
    glm::vec4                                  dir_light_dir;
    glm::vec4                                  dir_light_color;
    std::array<glm::mat4, kShadowCascadeCount> cascade_view_proj;
    glm::vec4                                  cascade_splits;
    glm::vec4                                  cascade_texel_sizes;
    glm::vec4                                  shadow_params; // x = shadow_enabled, y = depth_bias, z = normal_bias, w = point_light_count
    glm::vec4                                  ibl_params;    // x = has_ibl, y = ibl_intensity, z = max_prefilter_lod
    std::array<PointLightGPU, kMaxPointLights> point_lights;
};

constexpr std::uint32_t kSceneUboBinding = 0;
constexpr std::uint32_t kPositionSlot    = 0;
constexpr std::uint32_t kNormalSlot      = 1;
constexpr std::uint32_t kAlbedoSlot      = 2;
constexpr std::uint32_t kMaterialSlot    = 3;
constexpr std::uint32_t kEmissiveSlot    = 4;
constexpr std::uint32_t kShadowMapSlot   = 5;
constexpr std::uint32_t kIrradianceSlot  = 6;
constexpr std::uint32_t kPrefilterSlot   = 7;
constexpr std::uint32_t kBrdfLutSlot     = 8;
constexpr std::uint32_t kAoMapSlot       = 9;

glm::vec3 srgb_to_linear(const glm::vec3& c) {
    return glm::pow(glm::max(c, glm::vec3(0.0f)), glm::vec3(2.2f));
}

} // namespace

DeferredLightingPass::DeferredLightingPass(rhi::Device& device) {
    pipeline_desc_.topology = rhi::PrimitiveTopology::Triangles;
    pipeline_desc_.depth    = { .test = false, .write = false };
    pipeline_desc_.blend    = { .enabled = false };
    set_shaders(shaders::fullscreen_vert, shaders::deferred_lighting_frag);

    gbuffer_sampler_ = device.create_sampler({
        .min_filter = rhi::Filter::Nearest,
        .mag_filter = rhi::Filter::Nearest,
        .address_u  = rhi::AddressMode::ClampToEdge,
        .address_v  = rhi::AddressMode::ClampToEdge,
        .address_w  = rhi::AddressMode::ClampToEdge,
    });

    shadow_sampler_ = device.create_sampler({
        .address_u = rhi::AddressMode::ClampToEdge,
        .address_v = rhi::AddressMode::ClampToEdge,
        .address_w = rhi::AddressMode::ClampToEdge,
        .compare   = rhi::CompareOp::LessEqual,
    });

    ibl_cube_sampler_ = device.create_sampler({
        .min_filter = rhi::Filter::Linear,
        .mag_filter = rhi::Filter::Linear,
        .mip_filter = rhi::MipmapFilter::Linear,
        .address_u  = rhi::AddressMode::ClampToEdge,
        .address_v  = rhi::AddressMode::ClampToEdge,
        .address_w  = rhi::AddressMode::ClampToEdge,
    });

    brdf_lut_sampler_ = device.create_sampler({
        .min_filter = rhi::Filter::Linear,
        .mag_filter = rhi::Filter::Linear,
        .address_u  = rhi::AddressMode::ClampToEdge,
        .address_v  = rhi::AddressMode::ClampToEdge,
        .address_w  = rhi::AddressMode::ClampToEdge,
    });
}

void DeferredLightingPass::add_to_graph(fg::FrameGraph& graph, fg::Blackboard& blackboard,
                                        const std::shared_ptr<const ResolvedScene>& scene) {
    struct PassData {
        fg::ImageHandle position;
        fg::ImageHandle normal;
        fg::ImageHandle albedo;
        fg::ImageHandle material;
        fg::ImageHandle emissive;
        fg::ImageHandle shadow_map;
        fg::ImageHandle ao_map;
        std::array<glm::mat4, kShadowCascadeCount> cascade_view_proj{};
        glm::vec4       cascade_splits{ 0.0f };
        glm::vec4       cascade_texel_sizes{ 0.0f };
        IBLData         ibl{};
    };

    graph.add_graphics_pass<PassData>(name(),
        [&](fg::GraphicsBuilder& builder, PassData& data) {
            const auto& gbuffer = blackboard.get<GBufferData>();
            data.position = builder.read(gbuffer.position, rhi::ResourceUsage::FragmentShaderRead);
            data.normal   = builder.read(gbuffer.normal,   rhi::ResourceUsage::FragmentShaderRead);
            data.albedo   = builder.read(gbuffer.albedo,   rhi::ResourceUsage::FragmentShaderRead);
            data.material = builder.read(gbuffer.material, rhi::ResourceUsage::FragmentShaderRead);
            data.emissive = builder.read(gbuffer.emissive, rhi::ResourceUsage::FragmentShaderRead);

            if (const auto* shadow = blackboard.try_get<ShadowData>()) {
                data.shadow_map          = builder.read(shadow->shadow_map, rhi::ResourceUsage::FragmentShaderRead);
                data.cascade_view_proj   = shadow->cascade_view_proj;
                data.cascade_splits      = shadow->cascade_splits;
                data.cascade_texel_sizes = shadow->cascade_texel_sizes;
            }
            if (const auto* ibl = blackboard.try_get<IBLData>()) {
                data.ibl = *ibl;
            }
            if (const auto* ao = blackboard.try_get<AOData>()) {
                if (ao->ao_map) {
                    data.ao_map = builder.read(ao->ao_map, rhi::ResourceUsage::FragmentShaderRead);
                }
            }

            const auto& main = blackboard.get<MainTargetData>();
            if (main.color) {
                builder.write_color(0, main.color, { .load = rhi::LoadOp::DontCare });
            }
        },
        [this, scene](const PassData& data, const fg::Resources& res, RenderContext& ctx) {
            auto& cmd = ctx.commands();
            cmd.bind_pipeline(get_or_create_pipeline(ctx.device(), res.attachment_formats()));

            const auto& render_data = scene->data;
            const auto& view        = render_data.camera_.view_;
            DeferredSceneUBO ubo{};
            ubo.view_pos            = glm::vec4(render_data.camera_.position_, 1.0f);
            ubo.view_row2           = glm::vec4(view[0][2], view[1][2], view[2][2], view[3][2]);
            ubo.ambient_color       = glm::vec4(srgb_to_linear(render_data.environment_.ambient_color_), 0.0f);
            ubo.clear_color         = glm::vec4(srgb_to_linear(glm::vec3(render_data.environment_.clear_color_)), 1.0f);
            ubo.cascade_view_proj   = data.cascade_view_proj;
            ubo.cascade_splits      = data.cascade_splits;
            ubo.cascade_texel_sizes = data.cascade_texel_sizes;
            ubo.shadow_params.x     = data.shadow_map ? 1.0f : 0.0f;

            if (render_data.directional_light_) {
                const auto& light   = *render_data.directional_light_;
                ubo.dir_light_dir   = glm::vec4(glm::normalize(light.direction_), 1.0f);
                ubo.dir_light_color = glm::vec4(srgb_to_linear(light.color_) * light.intensity_, 0.0f);
                ubo.shadow_params.y = light.shadow_.depth_bias_;
                ubo.shadow_params.z = light.shadow_.normal_bias_;
            } else {
                ubo.dir_light_dir   = glm::vec4(0.0f, -1.0f, 0.0f, 0.0f);
                ubo.dir_light_color = glm::vec4(0.0f);
            }

            const std::uint32_t point_count = static_cast<std::uint32_t>(
                std::min<std::size_t>(render_data.point_lights_.size(), kMaxPointLights));
            ubo.shadow_params.w = static_cast<float>(point_count);
            for (std::uint32_t i = 0; i < point_count; ++i) {
                const auto& pl = render_data.point_lights_[i];
                ubo.point_lights[i].position_range  = glm::vec4(pl.position_, pl.range_);
                ubo.point_lights[i].color_intensity = glm::vec4(srgb_to_linear(pl.color_) * pl.intensity_, 0.0f);
            }

            const bool has_ibl = data.ibl.irradiance_view != nullptr &&
                                 data.ibl.prefilter_view != nullptr &&
                                 data.ibl.brdf_lut_view != nullptr;
            const bool has_ao = static_cast<bool>(data.ao_map);
            ubo.ibl_params = {
                has_ibl ? 1.0f : 0.0f,
                render_data.environment_.ibl_intensity_,
                data.ibl.max_prefilter_lod,
                has_ao ? 1.0f : 0.0f,
            };

            ctx.push_uniform(kSceneUboBinding, ubo);

            cmd.bind_sampled_image(kPositionSlot, res.sampled_view(data.position), *gbuffer_sampler_);
            cmd.bind_sampled_image(kNormalSlot,   res.sampled_view(data.normal),   *gbuffer_sampler_);
            cmd.bind_sampled_image(kAlbedoSlot,   res.sampled_view(data.albedo),   *gbuffer_sampler_);
            cmd.bind_sampled_image(kMaterialSlot, res.sampled_view(data.material), *gbuffer_sampler_);
            cmd.bind_sampled_image(kEmissiveSlot, res.sampled_view(data.emissive), *gbuffer_sampler_);
            if (data.shadow_map) {
                cmd.bind_sampled_image(kShadowMapSlot, res.sampled_view(data.shadow_map), *shadow_sampler_);
            }
            if (has_ibl) {
                cmd.bind_sampled_image(kIrradianceSlot, *data.ibl.irradiance_view, *ibl_cube_sampler_);
                cmd.bind_sampled_image(kPrefilterSlot,  *data.ibl.prefilter_view,  *ibl_cube_sampler_);
                cmd.bind_sampled_image(kBrdfLutSlot,    *data.ibl.brdf_lut_view,   *brdf_lut_sampler_);
            }
            if (has_ao) {
                cmd.bind_sampled_image(kAoMapSlot, res.sampled_view(data.ao_map), *gbuffer_sampler_);
            }

            cmd.draw(3);
        });
}

} // namespace vulchovy::render
