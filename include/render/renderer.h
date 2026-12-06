#pragma once

#include "render/render_data.h"
#include "render/render_target.h"
#include "render/resources/material.h"
#include "render/resources/mesh_data.h"
#include "render/resources/resources_handle.h"
#include "render/resources/texture_data.h"
#include <cstdint>
#include <memory>

namespace vulchovy::rhi{
class Device;
}

namespace vulchovy::render {

class Renderer {
public:
    explicit Renderer(rhi::Device& device);
    ~Renderer();

    MeshHandle create_mesh(const MeshData& data);
    void destroy_mesh(MeshHandle mesh);

    MaterialHandle create_material(const Material& material);
    void update_material(MaterialHandle handle, const Material& material);
    void destroy_material(MaterialHandle material);

    TextureHandle create_texture(const TextureData& texture);
    void destroy_texture(TextureHandle texture);

    // end_frame() 返回不代表 GPU 已完成。render() 录制失败后该帧只能 abort_frame()。
    void begin_frame();
    void end_frame();
    void abort_frame();

    void render(const RenderData& data, std::uint32_t width, std::uint32_t height);
    void render(const RenderData& data, const RenderAttachments& attachments);

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};
}
