#pragma once

#include "render/renderer.h"

namespace vulchovy::render::detail {

class RendererBackend {
public:
    virtual ~RendererBackend() = default;
    virtual MeshHandle create_mesh(const MeshData& data) = 0;
    virtual void destroy_mesh(MeshHandle mesh) = 0;
    virtual MaterialHandle create_material(const Material& material) = 0;
    virtual void update_material(MaterialHandle handle, const Material& material) = 0;
    virtual void destroy_material(MaterialHandle material) = 0;
    virtual TextureHandle create_texture(const TextureData& texture) = 0;
    virtual void destroy_texture(TextureHandle texture) = 0;
    virtual void render(const RenderData& data, gfx::RenderTarget* target) = 0;
};

} // namespace vulchovy::render::detail
