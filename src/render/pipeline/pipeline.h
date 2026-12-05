#pragma once

#include "render/pipeline/pass.h"
#include "render/resources/resource_manager.h"

#include <memory>
#include <vector>

namespace vulchovy::rhi { class Device; }

namespace vulchovy::render {

struct RenderData;
struct RenderAttachments;

class Pipeline {
public:
    Pipeline(rhi::Device& device, ResourceManager& resources);

    void render(const RenderData& data, const RenderAttachments* attachments,
                std::uint32_t width, std::uint32_t height);

private:
    rhi::Device&      device_;
    ResourceManager&  resources_;
    std::vector<std::unique_ptr<Pass>> passes_;

    // Per-frame resolved buffers; reused across frames to avoid allocation.
    std::vector<MeshDraw>   meshes_;
    std::vector<SpriteDraw> sprites_;
};

} // namespace vulchovy::render
