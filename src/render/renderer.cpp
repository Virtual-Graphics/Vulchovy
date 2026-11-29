#include "render/renderer.h"

#include "rhi/device.h"
#include "render/renderer_backend.h"

namespace vulchovy::render {

Renderer::Renderer(rhi::Device& device) : backend_(device.create_renderer()) {}
Renderer::~Renderer() = default;

MeshHandle Renderer::create_mesh(const MeshData& data) { return backend_->create_mesh(data); }
void Renderer::destroy_mesh(MeshHandle mesh) { backend_->destroy_mesh(mesh); }
MaterialHandle Renderer::create_material(const Material& material) { return backend_->create_material(material); }
void Renderer::update_material(MaterialHandle handle, const Material& material) { backend_->update_material(handle, material); }
void Renderer::destroy_material(MaterialHandle material) { backend_->destroy_material(material); }
TextureHandle Renderer::create_texture(const TextureData& texture) { return backend_->create_texture(texture); }
void Renderer::destroy_texture(TextureHandle texture) { backend_->destroy_texture(texture); }
void Renderer::render(const RenderData& data, rhi::RenderTarget* target) { backend_->render(data, target); }

} // namespace vulchovy::render
