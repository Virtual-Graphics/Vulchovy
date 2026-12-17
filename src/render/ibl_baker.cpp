#include "render/ibl_baker.h"

#include "render/render_blackboard.h"
#include "render/resources/texture.h"
#include "render/shaders/embedded_shaders.h"
#include "rhi/device.h"

#include <algorithm>
#include <array>
#include <bit>
#include <glm/geometric.hpp>

namespace vulchovy::render {
namespace {

struct alignas(16) EquirectToCubeUBO {
    glm::vec4 sun_direction; // xyz = toward sun, w = has_sun
    glm::vec4 sun_color;     // rgb = sun color * intensity, w = has_equirect_map
    glm::vec4 ambient_color; // rgb = ambient tint
};

struct alignas(16) PrefilterUBO {
    glm::vec4 params; // x = roughness, y = env_resolution
};

constexpr std::uint32_t kWorkgroupSize = 8;

constexpr std::uint32_t dispatch_groups(std::uint32_t size) noexcept {
    return (size + kWorkgroupSize - 1u) / kWorkgroupSize;
}

} // namespace

IBLBaker::IBLBaker(rhi::Device& device) : device_(device) {}

void IBLBaker::ensure_resources() {
    if (initialized_) return;

    brdf_lut_pipeline_ = device_.create_compute_pipeline({
        .compute_shader = { shaders::ibl_brdf_lut_comp },
        .debug_name     = "IBLBrdfLut",
    });
    equirect_to_cube_pipeline_ = device_.create_compute_pipeline({
        .compute_shader = { shaders::ibl_equirect_to_cube_comp },
        .debug_name     = "IBLEquirectToCube",
    });
    irradiance_pipeline_ = device_.create_compute_pipeline({
        .compute_shader = { shaders::ibl_irradiance_comp },
        .debug_name     = "IBLIrradiance",
    });
    prefilter_pipeline_ = device_.create_compute_pipeline({
        .compute_shader = { shaders::ibl_prefilter_comp },
        .debug_name     = "IBLPrefilter",
    });

    equirect_sampler_ = device_.create_sampler({
        .min_filter = rhi::Filter::Linear,
        .mag_filter = rhi::Filter::Linear,
        .address_u  = rhi::AddressMode::Repeat,
        .address_v  = rhi::AddressMode::ClampToEdge,
        .address_w  = rhi::AddressMode::ClampToEdge,
    });
    cube_sampler_ = device_.create_sampler({
        .min_filter = rhi::Filter::Linear,
        .mag_filter = rhi::Filter::Linear,
        .mip_filter = rhi::MipmapFilter::Linear,
        .address_u  = rhi::AddressMode::ClampToEdge,
        .address_v  = rhi::AddressMode::ClampToEdge,
        .address_w  = rhi::AddressMode::ClampToEdge,
    });

    const auto storage_sampled = rhi::ImageUsage::Sampled | rhi::ImageUsage::Storage;

    brdf_lut_ = device_.create_image({
        .format     = rhi::ImageFormat::RG16Float,
        .extent     = { kBrdfLutSize, kBrdfLutSize, 1 },
        .mip_levels = 1,
        .usage      = storage_sampled,
        .debug_name = "IBLBrdfLut",
    });
    brdf_lut_storage_view_ = device_.create_default_image_view(brdf_lut_, rhi::ImageViewUsage::Storage);
    brdf_lut_sampled_view_ = device_.create_default_image_view(brdf_lut_, rhi::ImageViewUsage::Sampled);

    const std::uint32_t env_mip_levels = std::bit_width(kEnvSize);
    env_cube_ = device_.create_image({
        .format          = rhi::ImageFormat::RGBA16Float,
        .extent          = { kEnvSize, kEnvSize, 1 },
        .mip_levels      = env_mip_levels,
        .array_layers    = 6,
        .usage           = storage_sampled | rhi::ImageUsage::TransferSource | rhi::ImageUsage::TransferDestination,
        .cube_compatible = true,
        .debug_name      = "IBLEnvCube",
    });
    env_cube_storage_view_ = device_.create_default_image_view(env_cube_, rhi::ImageViewUsage::Storage);
    env_cube_sampled_view_ = device_.create_default_image_view(env_cube_, rhi::ImageViewUsage::Sampled);

    irradiance_cube_ = device_.create_image({
        .format          = rhi::ImageFormat::RGBA16Float,
        .extent          = { kIrradianceSize, kIrradianceSize, 1 },
        .mip_levels      = 1,
        .array_layers    = 6,
        .usage           = storage_sampled,
        .cube_compatible = true,
        .debug_name      = "IBLIrradianceCube",
    });
    irradiance_storage_view_ = device_.create_default_image_view(irradiance_cube_, rhi::ImageViewUsage::Storage);
    irradiance_sampled_view_ = device_.create_default_image_view(irradiance_cube_, rhi::ImageViewUsage::Sampled);

    prefilter_cube_ = device_.create_image({
        .format          = rhi::ImageFormat::RGBA16Float,
        .extent          = { kPrefilterSize, kPrefilterSize, 1 },
        .mip_levels      = kPrefilterMipLevels,
        .array_layers    = 6,
        .usage           = storage_sampled,
        .cube_compatible = true,
        .debug_name      = "IBLPrefilterCube",
    });
    for (std::uint32_t mip = 0; mip < kPrefilterMipLevels; ++mip) {
        prefilter_storage_views_[mip] = device_.create_image_view(prefilter_cube_, {
            .type       = rhi::ImageViewType::Cube,
            .kind       = rhi::ImageViewUsage::Storage,
            .format     = rhi::ImageFormat::RGBA16Float,
            .aspect     = rhi::ImageAspect::Color,
            .range      = { .base_mip_level = mip, .mip_level_count = 1, .base_array_layer = 0, .array_layer_count = 6 },
            .debug_name = "IBLPrefilterMipStorage",
        });
    }
    prefilter_sampled_view_ = device_.create_default_image_view(prefilter_cube_, rhi::ImageViewUsage::Sampled);

    initialized_ = true;
}

void IBLBaker::add_to_graph(fg::FrameGraph& graph, fg::Blackboard& blackboard,
                            const std::shared_ptr<const ResolvedScene>& scene) {
    const auto& env = scene->data.environment_;
    const bool active = (env.skybox_enabled_ || scene->skybox != nullptr) && env.ibl_intensity_ > 0.0f;
    if (!active) {
        return;
    }

    ensure_resources();

    CacheKey key{};
    key.skybox_ptr = scene->skybox;
    if (scene->skybox == nullptr) {
        key.ambient_color = env.ambient_color_;
        if (scene->data.directional_light_) {
            const auto& light = *scene->data.directional_light_;
            key.has_sun   = true;
            key.sun_dir   = -glm::normalize(light.direction_);
            key.sun_color = light.color_ * light.intensity_;
        }
    }

    const bool need_brdf = !brdf_baked_;
    const bool need_env  = !env_baked_ || !(key == cached_key_);

    if (need_brdf || need_env) {
        struct PassData {};
        graph.add_pass<PassData>("IBLBakePass",
            [](fg::Builder& builder, PassData&) {
                builder.set_side_effect(true);
            },
            [this, scene, key, need_brdf, need_env](const PassData&, const fg::Resources&, RenderContext& ctx) {
                auto& cmd = ctx.commands();

                if (need_brdf) {
                    cmd.bind_compute_pipeline(*brdf_lut_pipeline_);
                    cmd.bind_storage_image(0, *brdf_lut_storage_view_);
                    cmd.dispatch(dispatch_groups(kBrdfLutSize), dispatch_groups(kBrdfLutSize), 1);
                    brdf_baked_ = true;
                }

                if (need_env) {
                    // 1. Equirectangular / Procedural Sky -> EnvCubeMap
                    cmd.bind_compute_pipeline(*equirect_to_cube_pipeline_);
                    cmd.bind_storage_image(0, *env_cube_storage_view_);
                    if (scene->skybox != nullptr) {
                        cmd.bind_sampled_image(0, scene->skybox->view(), *equirect_sampler_);
                    }
                    ctx.push_uniform(0, EquirectToCubeUBO{
                        glm::vec4(key.sun_dir, key.has_sun ? 1.0f : 0.0f),
                        glm::vec4(key.sun_color, scene->skybox != nullptr ? 1.0f : 0.0f),
                        glm::vec4(key.ambient_color, 0.0f),
                    });
                    cmd.dispatch(dispatch_groups(kEnvSize), dispatch_groups(kEnvSize), 6);

                    const rhi::ImageBarrier env_to_transfer{
                        .image  = env_cube_.get(),
                        .before = rhi::ResourceUsage::ComputeShaderWrite,
                        .after  = rhi::ResourceUsage::TransferDst,
                    };
                    cmd.pipeline_barrier({ .images = std::span{ &env_to_transfer, 1 } });

                    cmd.generate_mipmaps(*env_cube_);

                    const rhi::ImageBarrier env_to_read{
                        .image  = env_cube_.get(),
                        .before = rhi::ResourceUsage::TransferDst,
                        .after  = rhi::ResourceUsage::ComputeShaderRead,
                    };
                    cmd.pipeline_barrier({ .images = std::span{ &env_to_read, 1 } });

                    // 2. EnvCubeMap -> IrradianceCubeMap
                    cmd.bind_compute_pipeline(*irradiance_pipeline_);
                    cmd.bind_sampled_image(0, *env_cube_sampled_view_, *cube_sampler_);
                    cmd.bind_storage_image(0, *irradiance_storage_view_);
                    cmd.dispatch(dispatch_groups(kIrradianceSize), dispatch_groups(kIrradianceSize), 6);

                    // 3. EnvCubeMap -> PrefilterCubeMap (all roughness mips)
                    cmd.bind_compute_pipeline(*prefilter_pipeline_);
                    cmd.bind_sampled_image(0, *env_cube_sampled_view_, *cube_sampler_);
                    for (std::uint32_t mip = 0; mip < kPrefilterMipLevels; ++mip) {
                        const std::uint32_t mip_size = std::max(1u, kPrefilterSize >> mip);
                        const float roughness = static_cast<float>(mip) / static_cast<float>(kPrefilterMipLevels - 1u);
                        ctx.push_uniform(0, PrefilterUBO{ { roughness, static_cast<float>(kEnvSize), 0.0f, 0.0f } });
                        cmd.bind_storage_image(0, *prefilter_storage_views_[mip]);
                        cmd.dispatch(dispatch_groups(mip_size), dispatch_groups(mip_size), 6);
                    }

                    cached_key_ = key;
                    env_baked_  = true;
                }

                const std::array<rhi::ImageBarrier, 3> final_barriers{
                    rhi::ImageBarrier{
                        .image  = brdf_lut_.get(),
                        .before = rhi::ResourceUsage::ComputeShaderWrite,
                        .after  = rhi::ResourceUsage::FragmentShaderRead,
                    },
                    rhi::ImageBarrier{
                        .image  = irradiance_cube_.get(),
                        .before = rhi::ResourceUsage::ComputeShaderWrite,
                        .after  = rhi::ResourceUsage::FragmentShaderRead,
                    },
                    rhi::ImageBarrier{
                        .image  = prefilter_cube_.get(),
                        .before = rhi::ResourceUsage::ComputeShaderWrite,
                        .after  = rhi::ResourceUsage::FragmentShaderRead,
                    },
                };
                cmd.pipeline_barrier({ .images = final_barriers });
            });
    }

    blackboard.set<IBLData>(IBLData{
        .irradiance_view   = irradiance_sampled_view_.get(),
        .prefilter_view    = prefilter_sampled_view_.get(),
        .brdf_lut_view     = brdf_lut_sampled_view_.get(),
        .max_prefilter_lod = static_cast<float>(kPrefilterMipLevels - 1u),
    });
}

} // namespace vulchovy::render
