#include "render/resources/resource_manager.h"

#include "rhi/device.h"
#include "rhi/log.h"
#include "render/resources/mesh_gpu.h"
#include "render/resources/texture.h"

#include <atomic>
#include <limits>
#include <span>
#include <stdexcept>
#include <utility>

namespace vulchovy::render {
namespace {

std::uint64_t next_resource_id() {
    static std::atomic_uint64_t next{ 1 };
    return next.fetch_add(1, std::memory_order_relaxed);
}

} // namespace

ResourceManager::ResourceManager(rhi::Device& device) : device_(device) {}

ResourceManager::~ResourceManager() {
    rhi::log::debug("ResourceManager: releasing GPU cache ({} meshes, {} materials, {} textures)", meshes_.size(), materials_.size(),
                    textures_.size());
}

MeshHandle ResourceManager::create_mesh(const MeshData& data) {
    if (data.indices_.size() > std::numeric_limits<std::uint32_t>::max()) {
        throw std::invalid_argument("Mesh has too many indices");
    }
    if (!data.indices_.empty() && data.vertices_.empty()) {
        throw std::invalid_argument("Indexed mesh requires vertices");
    }

    auto mesh = std::make_unique<MeshGPU>();
    const auto vertices = std::as_bytes(std::span{ data.vertices_ });
    const auto indices = std::as_bytes(std::span{ data.indices_ });
    if (!vertices.empty()) {
        mesh->vertices = device_.create_buffer({ .size_bytes = vertices.size(), .usage = rhi::BufferUsage::Vertex });
        device_.upload_buffer(*mesh->vertices, vertices);
    }
    if (!indices.empty()) {
        mesh->indices = device_.create_buffer({ .size_bytes = indices.size(), .usage = rhi::BufferUsage::Index });
        device_.upload_buffer(*mesh->indices, indices);
    }
    mesh->index_count = static_cast<std::uint32_t>(data.indices_.size());
    MeshHandle handle{ next_resource_id() };
    meshes_.emplace(handle.value_, std::move(mesh));
    rhi::log::debug("Created mesh {} ({} vertices, {} indices)", handle.value_, data.vertices_.size(), data.indices_.size());
    return handle;
}

void ResourceManager::destroy_mesh(MeshHandle mesh) {
    if (meshes_.erase(mesh.value_) == 0) {
        rhi::log::error("Invalid mesh handle: {}", mesh.value_);
        throw std::invalid_argument("Invalid mesh handle");
    }
    rhi::log::debug("Destroyed mesh {}", mesh.value_);
}

const MeshGPU* ResourceManager::find_mesh(MeshHandle handle) const {
    const auto it = meshes_.find(handle.value_);
    return it == meshes_.end() ? nullptr : it->second.get();
}

MaterialHandle ResourceManager::create_material(const Material& material) {
    MaterialHandle handle{ next_resource_id() };
    materials_.emplace(handle.value_, material);
    rhi::log::debug("Created material {}", handle.value_);
    return handle;
}

void ResourceManager::update_material(MaterialHandle handle, const Material& material) {
    auto it = materials_.find(handle.value_);
    if (it == materials_.end()) {
        rhi::log::error("Invalid material handle: {}", handle.value_);
        throw std::invalid_argument("Invalid material handle");
    }
    it->second = material;
    rhi::log::trace("Updated material {}", handle.value_);
}

void ResourceManager::destroy_material(MaterialHandle material) {
    if (materials_.erase(material.value_) == 0) {
        rhi::log::error("Invalid material handle: {}", material.value_);
        throw std::invalid_argument("Invalid material handle");
    }
    rhi::log::debug("Destroyed material {}", material.value_);
}

const Material* ResourceManager::find_material(MaterialHandle handle) const {
    const auto it = materials_.find(handle.value_);
    return it == materials_.end() ? nullptr : &it->second;
}

TextureHandle ResourceManager::create_texture(const TextureData& texture) {
    std::unique_ptr<Texture> gpu_texture;
    switch (texture.format_) {
    case TextureFormat::RGBA8:
        gpu_texture = Texture::create_rgba8_2d(device_, texture.width_, texture.height_, texture.pixels_);
        break;
    case TextureFormat::RGBA32Float:
        gpu_texture = Texture::create_rgba32f_2d(device_, texture.width_, texture.height_,
                                                 std::as_bytes(std::span{ texture.pixels_ }));
        break;
    default:
        throw std::invalid_argument("Unsupported texture format");
    }
    TextureHandle handle{ next_resource_id() };
    textures_.emplace(handle.value_, std::move(gpu_texture));
    rhi::log::debug("Created texture {} ({}x{})", handle.value_, texture.width_, texture.height_);
    return handle;
}

void ResourceManager::destroy_texture(TextureHandle texture) {
    if (textures_.erase(texture.value_) == 0) {
        rhi::log::error("Invalid texture handle: {}", texture.value_);
        throw std::invalid_argument("Invalid texture handle");
    }
    rhi::log::debug("Destroyed texture {}", texture.value_);
}

const Texture* ResourceManager::find_texture(TextureHandle handle) const {
    const auto it = textures_.find(handle.value_);
    return it == textures_.end() ? nullptr : it->second.get();
}

} // namespace vulchovy::render
