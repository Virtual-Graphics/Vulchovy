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

    // 把 data 中的 handle 解析为 GPU 资源；无效 handle 抛 std::invalid_argument，不触碰命令缓冲。
    void prepare(const RenderData& data);
    // 把最近一次 prepare() 的结果录制到 ctx 的当前帧。
    void record(RenderContext& ctx, const RenderData& data, const RenderAttachments* attachments,
                std::uint32_t width, std::uint32_t height);

private:
    ResourceManager&  resources_;
    std::vector<std::unique_ptr<Pass>> passes_;

    // Per-frame resolved buffers; reused across frames to avoid allocation.
    std::vector<MeshDraw>   meshes_;
    std::vector<SpriteDraw> sprites_;
};

} // namespace vulchovy::render
