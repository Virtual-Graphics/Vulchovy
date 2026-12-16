#include "render/resources/resource_manager.h"

#include "rhi/device.h"
#include "rhi/log.h"
#include "render/resources/mesh_gpu.h"
#include "render/resources/texture.h"

#include <algorithm>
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

rhi::AddressMode to_address_mode(TextureWrap wrap) {
    switch (wrap) {
        case TextureWrap::Repeat:         return rhi::AddressMode::Repeat;
        case TextureWrap::MirroredRepeat: return rhi::AddressMode::MirroredRepeat;
        case TextureWrap::ClampToEdge:    return rhi::AddressMode::ClampToEdge;
    }
    return rhi::AddressMode::Repeat;
}

rhi::Filter to_filter(TextureFilter filter) {
    switch (filter) {
        case TextureFilter::Nearest: return rhi::Filter::Nearest;
        case TextureFilter::Linear:  return rhi::Filter::Linear;
    }
    return rhi::Filter::Linear;
}

AABB compute_local_bounds(const MeshData& data) {
    if (data.bounds_min_ != data.bounds_max_ &&
        data.bounds_min_.x <= data.bounds_max_.x &&
        data.bounds_min_.y <= data.bounds_max_.y &&
        data.bounds_min_.z <= data.bounds_max_.z) {
        return AABB{ data.bounds_min_, data.bounds_max_ };
    }
    if (data.vertices_.empty()) return AABB{};
    glm::vec3 min_p = data.vertices_[0].position;
    glm::vec3 max_p = data.vertices_[0].position;
    for (const auto& v : data.vertices_) {
        min_p = glm::min(min_p, v.position);
        max_p = glm::max(max_p, v.position);
    }
    return AABB{ min_p, max_p };
}

AABB compute_submesh_bounds(const MeshData& data, const SubMesh& sub, const AABB& fallback) {
    if (sub.index_count_ == 0 || data.vertices_.empty()) {
        return fallback;
    }
    const std::size_t vert_count = data.vertices_.size();
    bool initialized             = false;
    glm::vec3 min_p{ 0.0f };
    glm::vec3 max_p{ 0.0f };
    const std::size_t end = static_cast<std::size_t>(sub.index_offset_) + sub.index_count_;
    for (std::size_t i = sub.index_offset_; i < end; ++i) {
        const std::uint32_t vi = data.indices_[i];
        if (vi >= vert_count) continue;
        const glm::vec3& p = data.vertices_[vi].position;
        if (!initialized) {
            min_p = max_p = p;
            initialized   = true;
        } else {
            min_p = glm::min(min_p, p);
            max_p = glm::max(max_p, p);
        }
    }
    return initialized ? AABB{ min_p, max_p } : fallback;
}

} // namespace

ResourceManager::ResourceManager(rhi::Device& device) : device_(device) {
    const std::uint8_t white[4]{ 255, 255, 255, 255 };
    const std::uint8_t flat_normal[4]{ 128, 128, 255, 255 };
    default_white_       = Texture::create_rgba8_2d(device_, 1, 1, white);
    default_flat_normal_ = Texture::create_rgba8_2d(device_, 1, 1, flat_normal);
}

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
    mesh->index_count  = static_cast<std::uint32_t>(data.indices_.size());
    mesh->local_bounds = compute_local_bounds(data);
    if (data.submeshes_.empty()) {
        if (mesh->index_count > 0) {
            mesh->submeshes.push_back(SubMesh{ 0, mesh->index_count, 0 });
            mesh->submesh_bounds.push_back(mesh->local_bounds);
        }
    } else {
        mesh->submesh_bounds.reserve(data.submeshes_.size());
        for (const auto& sub : data.submeshes_) {
            if (static_cast<std::uint64_t>(sub.index_offset_) + sub.index_count_ > mesh->index_count) {
                throw std::invalid_argument("SubMesh index range exceeds mesh index buffer");
            }
            mesh->submesh_bounds.push_back(compute_submesh_bounds(data, sub, mesh->local_bounds));
        }
        mesh->submeshes = data.submeshes_;
    }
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
    const float requested_aniso = texture.min_filter_ == TextureFilter::Nearest ? 1.0f : texture.max_anisotropy_;
    const float clamped_aniso   = std::clamp(requested_aniso, 1.0f, device_.limits().max_sampler_anisotropy);
    const rhi::SamplerDesc sampler{
        .min_filter     = to_filter(texture.min_filter_),
        .mag_filter     = to_filter(texture.mag_filter_),
        .mip_filter     = texture.min_filter_ == TextureFilter::Nearest ? rhi::MipmapFilter::Nearest : rhi::MipmapFilter::Linear,
        .address_u      = to_address_mode(texture.wrap_u_),
        .address_v      = to_address_mode(texture.wrap_v_),
        .address_w      = rhi::AddressMode::ClampToEdge,
        .max_anisotropy = clamped_aniso,
    };
    std::unique_ptr<Texture> gpu_texture;
    switch (texture.format_) {
    case TextureFormat::RGBA8_UNORM:
        gpu_texture = Texture::create_rgba8_2d(device_, texture.width_, texture.height_, texture.pixels_, sampler,
                                               texture.generate_mipmaps_);
        break;
    case TextureFormat::RGBA8_SRGB:
        gpu_texture = Texture::create_rgba8_srgb_2d(device_, texture.width_, texture.height_, texture.pixels_, sampler,
                                                    texture.generate_mipmaps_);
        break;
    case TextureFormat::RGBA32Float:
        gpu_texture = Texture::create_rgba32f_2d(device_, texture.width_, texture.height_,
                                                 std::as_bytes(std::span{ texture.pixels_ }), sampler,
                                                 texture.generate_mipmaps_);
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

AABB compute_submesh_bounds(const MeshData& data, const SubMesh& sub, const AABB& fallback) {
    if (sub.index_count_ == 0 || data.vertices_.empty()) {
        return fallback;
    }
    const std::size_t vert_count = data.vertices_.size();
    bool initialized             = false;
    glm::vec3 min_p{ 0.0f };
    glm::vec3 max_p{ 0.0f };
    const std::size_t end = static_cast<std::size_t>(sub.index_offset_) + sub.index_count_;
    for (std::size_t i = sub.index_offset_; i < end; ++i) {
        const std::uint32_t vi = data.indices_[i];
        if (vi >= vert_count) continue;
        const glm::vec3& p = data.vertices_[vi].position;
        if (!initialized) {
            min_p = max_p = p;
            initialized   = true;
        } else {
            min_p = glm::min(min_p, p);
            max_p = glm::max(max_p, p);
        }
    }
    return initialized ? AABB{ min_p, max_p } : fallback;
}

} // namespace vulchovy::render
