#pragma once
#include "render/pipeline/pass.h"
#include <memory>
#include <vector>

namespace vulchovy::rhi {
class Device;
} // namespace vulchovy::rhi

namespace vulchovy::render {

struct RenderData;

// Owns the ordered passes. Passes run in creation order, so adding a pass is
// just one more make_unique + push_back in the constructor.
class Pipeline {
public:
    explicit Pipeline(rhi::Device& device);

    void render(const RenderData& data, const RenderAttachments* attachments, std::uint32_t width, std::uint32_t height, const std::vector<DrawItem>& items);

private:
    rhi::Device& device_;
    std::vector<std::unique_ptr<Pass>> passes_;
};

} // namespace vulchovy::render
