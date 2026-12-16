#pragma once

#include "render/resources/material.h"
#include "render/resources/mesh_data.h"
#include "render/resources/resources_handle.h"
#include "render/resources/texture_data.h"

#include <cstdint>
#include <memory>
#include <unordered_map>

namespace vulchovy::rhi {
class Device;
}

namespace vulchovy::render {

struct MeshGPU;
class Texture;

// Owns the GPU-side mesh, material, and texture caches for a Renderer.
class ResourceManager {
public:
    explicit ResourceManager(rhi::Device& device);
    ~ResourceManager();

    ResourceManager(const ResourceManager&)            = delete;
    ResourceManager& operator=(const ResourceManager&) = delete;

    MeshHandle create_mesh(const MeshData& data);
    void destroy_mesh(MeshHandle handle);
    const MeshGPU* find_mesh(MeshHandle handle) const;

    MaterialHandle create_material(const Material& material);
    void update_material(MaterialHandle handle, const Material& material);
    void destroy_material(MaterialHandle handle);
    const Material* find_material(MaterialHandle handle) const;

    TextureHandle create_texture(const TextureData& texture);
    void destroy_texture(TextureHandle handle);
    const Texture* find_texture(TextureHandle handle) const;

    const Texture& default_white_texture() const { return *default_white_; }
    const Texture& default_flat_normal_texture() const { return *default_flat_normal_; }

private:
    rhi::Device& device_;
    std::unique_ptr<Texture> default_white_;
    std::unique_ptr<Texture> default_flat_normal_;
    std::unordered_map<std::uint64_t, std::unique_ptr<MeshGPU>> meshes_;
    std::unordered_map<std::uint64_t, Material> materials_;
    std::unordered_map<std::uint64_t, std::unique_ptr<Texture>> textures_;
};

} // namespace vulchovy::render
