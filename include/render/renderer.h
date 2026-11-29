#pragma once

#include "render/render_data.h"
#include "render/resources/material.h"
#include "render/resources/mesh_data.h"
#include "render/resources/resources_handle.h"
#include "render/resources/texture_data.h"
#include <memory>

namespace vulchovy::gfx{
class Device;
class RenderTarget;
}

namespace vulchovy::render {
namespace detail {
class RendererBackend;
}


class Renderer {
public:
    explicit Renderer(gfx::Device& device);
    ~Renderer();

    MeshHandle create_mesh(const MeshData& data);
    void destroy_mesh(MeshHandle mesh);

    MaterialHandle create_material(const Material& material);
    void update_material(MaterialHandle handle, const Material& material);
    void destroy_material(MaterialHandle material);

    TextureHandle create_texture(const TextureData& texture);
    void destroy_texture(TextureHandle texture);

    void render(const RenderData& data, gfx::RenderTarget* target = nullptr);
private:
    std::unique_ptr<detail::RendererBackend> backend_;
};
}
