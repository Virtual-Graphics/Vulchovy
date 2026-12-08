#pragma once

#include "render/frame_graph/blackboard.h"
#include "render/frame_graph/frame_graph.h"
#include "render/passes/pass.h"
#include "rhi/image.h"
#include "rhi/image_view.h"
#include "rhi/pipeline.h"
#include "rhi/sampler.h"

#include <array>
#include <cstdint>
#include <glm/vec3.hpp>
#include <memory>

namespace vulchovy::rhi {
class Device;
} // namespace vulchovy::rhi

namespace vulchovy::render {

class IBLBaker {
public:
    static constexpr std::uint32_t kEnvSize            = 512;
    static constexpr std::uint32_t kIrradianceSize     = 32;
    static constexpr std::uint32_t kPrefilterSize      = 128;
    static constexpr std::uint32_t kPrefilterMipLevels = 5;
    static constexpr std::uint32_t kBrdfLutSize        = 256;

    explicit IBLBaker(rhi::Device& device);

    // Ensures IBL maps are baked for the current scene's skybox and publishes IBLData on blackboard
    // when a skybox (equirectangular or procedural) is active and ibl_intensity_ > 0.
    void add_to_graph(fg::FrameGraph& graph, fg::Blackboard& blackboard,
                      const std::shared_ptr<const ResolvedScene>& scene);

private:
    struct CacheKey {
        const Texture* skybox_ptr   = nullptr;
        bool           has_sun      = false;
        glm::vec3      sun_dir{ 0.0f };
        glm::vec3      sun_color{ 0.0f };
        glm::vec3      ambient_color{ 0.0f };

        bool operator==(const CacheKey&) const = default;
    };

    void ensure_resources();

    rhi::Device& device_;
    bool         initialized_ = false;
    bool         brdf_baked_  = false;
    bool         env_baked_   = false;
    CacheKey     cached_key_{};

    std::shared_ptr<rhi::ComputePipeline> brdf_lut_pipeline_;
    std::shared_ptr<rhi::ComputePipeline> equirect_to_cube_pipeline_;
    std::shared_ptr<rhi::ComputePipeline> irradiance_pipeline_;
    std::shared_ptr<rhi::ComputePipeline> prefilter_pipeline_;

    std::shared_ptr<rhi::Sampler> equirect_sampler_;
    std::shared_ptr<rhi::Sampler> cube_sampler_;

    std::shared_ptr<rhi::Image>     brdf_lut_;
    std::shared_ptr<rhi::ImageView> brdf_lut_storage_view_;
    std::shared_ptr<rhi::ImageView> brdf_lut_sampled_view_;

    std::shared_ptr<rhi::Image>     env_cube_;
    std::shared_ptr<rhi::ImageView> env_cube_storage_view_;
    std::shared_ptr<rhi::ImageView> env_cube_sampled_view_;

    std::shared_ptr<rhi::Image>     irradiance_cube_;
    std::shared_ptr<rhi::ImageView> irradiance_storage_view_;
    std::shared_ptr<rhi::ImageView> irradiance_sampled_view_;

    std::shared_ptr<rhi::Image>     prefilter_cube_;
    std::array<std::shared_ptr<rhi::ImageView>, kPrefilterMipLevels> prefilter_storage_views_;
    std::shared_ptr<rhi::ImageView> prefilter_sampled_view_;
};

} // namespace vulchovy::render
