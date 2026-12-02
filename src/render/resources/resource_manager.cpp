#include "render/resources/resource_manager.h"

#include "rhi/log.h"
#include "rhi/opengl/image.h"
#include "rhi/opengl/sampler.h"
#include "rhi/opengl/texture.h"
#include "render/resources/mesh_gpu.h"

#include <atomic>
#include <limits>
#include <stdexcept>
#include <utility>

namespace vulchovy::render {
namespace {

std::uint64_t next_resource_id() {
    static std::atomic_uint64_t next{ 1 };
    return next.fetch_add(1, std::memory_order_relaxed);
}

} // namespace

ResourceManager::ResourceManager(const rhi::LogSink& log) : log_(log) {}

ResourceManager::~ResourceManager() {
    rhi::detail::LogScope log_scope(&log_);
    ::vulchovy::rhi::detail::log(::vulchovy::rhi::LogLevel::Debug, "ResourceManager: releasing GPU cache ({} meshes, {} materials, {} textures)",
                                 meshes_.size(), materials_.size(), textures_.size());
}

MeshHandle ResourceManager::create_mesh(const MeshData& data) {
    rhi::detail::LogScope log_scope(&log_);
    auto mesh = std::make_unique<MeshGPU>(data);
    MeshHandle handle{ next_resource_id() };
    meshes_.emplace(handle.value_, std::move(mesh));
    ::vulchovy::rhi::detail::log(::vulchovy::rhi::LogLevel::Debug, "Created mesh {} ({} vertices, {} indices)", handle.value_, data.vertices_.size(),
                                 data.indices_.size());
    return handle;
}

void ResourceManager::destroy_mesh(MeshHandle mesh) {
    rhi::detail::LogScope log_scope(&log_);
    if (meshes_.erase(mesh.value_) == 0) {
        ::vulchovy::rhi::detail::log(::vulchovy::rhi::LogLevel::Error, "Invalid mesh handle: {}", mesh.value_);
        throw std::invalid_argument("Invalid mesh handle");
    }
    ::vulchovy::rhi::detail::log(::vulchovy::rhi::LogLevel::Debug, "Destroyed mesh {}", mesh.value_);
}

const MeshGPU* ResourceManager::find_mesh(MeshHandle handle) const {
    const auto it = meshes_.find(handle.value_);
    return it == meshes_.end() ? nullptr : it->second.get();
}

MaterialHandle ResourceManager::create_material(const Material& material) {
    rhi::detail::LogScope log_scope(&log_);
    MaterialHandle handle{ next_resource_id() };
    materials_.emplace(handle.value_, material);
    ::vulchovy::rhi::detail::log(::vulchovy::rhi::LogLevel::Debug, "Created material {}", handle.value_);
    return handle;
}

void ResourceManager::update_material(MaterialHandle handle, const Material& material) {
    rhi::detail::LogScope log_scope(&log_);
    auto it = materials_.find(handle.value_);
    if (it == materials_.end()) {
        ::vulchovy::rhi::detail::log(::vulchovy::rhi::LogLevel::Error, "Invalid material handle: {}", handle.value_);
        throw std::invalid_argument("Invalid material handle");
    }
    it->second = material;
    ::vulchovy::rhi::detail::log(::vulchovy::rhi::LogLevel::Trace, "Updated material {}", handle.value_);
}

void ResourceManager::destroy_material(MaterialHandle material) {
    rhi::detail::LogScope log_scope(&log_);
    if (materials_.erase(material.value_) == 0) {
        ::vulchovy::rhi::detail::log(::vulchovy::rhi::LogLevel::Error, "Invalid material handle: {}", material.value_);
        throw std::invalid_argument("Invalid material handle");
    }
    ::vulchovy::rhi::detail::log(::vulchovy::rhi::LogLevel::Debug, "Destroyed material {}", material.value_);
}

const Material* ResourceManager::find_material(MaterialHandle handle) const {
    const auto it = materials_.find(handle.value_);
    return it == materials_.end() ? nullptr : &it->second;
}

TextureHandle ResourceManager::create_texture(const TextureData& texture) {
    rhi::detail::LogScope log_scope(&log_);
    if (texture.width_ == 0 || texture.height_ == 0) {
        throw std::invalid_argument("Texture dimensions must be non-zero");
    }
    if (texture.format_ != TextureFormat::RGBA8) {
        throw std::invalid_argument("Unsupported texture format");
    }

    constexpr auto max     = std::numeric_limits<std::uint64_t>::max();
    const auto pixel_count = static_cast<std::uint64_t>(texture.width_) * static_cast<std::uint64_t>(texture.height_);
    if (pixel_count > max / 4) {
        throw std::invalid_argument("Texture is too large");
    }
    const std::uint64_t expected = pixel_count * 4;
    if (texture.pixels_.size() != expected) {
        throw std::invalid_argument("Texture pixel data has an invalid size");
    }

    rhi::gl::Image image(rhi::gl::Image::Format::RGBA8, texture.width_, texture.height_, 1);
    image.set_data(texture.pixels_.data());
    rhi::gl::Sampler sampler(rhi::gl::Sampler::Spec::clamp_to_edge());

    TextureHandle handle{ next_resource_id() };
    textures_.emplace(handle.value_, std::make_unique<rhi::gl::Texture>(std::move(image), std::move(sampler)));
    ::vulchovy::rhi::detail::log(::vulchovy::rhi::LogLevel::Debug, "Created texture {} ({}x{})", handle.value_, texture.width_, texture.height_);
    return handle;
}

void ResourceManager::destroy_texture(TextureHandle texture) {
    rhi::detail::LogScope log_scope(&log_);
    if (textures_.erase(texture.value_) == 0) {
        ::vulchovy::rhi::detail::log(::vulchovy::rhi::LogLevel::Error, "Invalid texture handle: {}", texture.value_);
        throw std::invalid_argument("Invalid texture handle");
    }
    ::vulchovy::rhi::detail::log(::vulchovy::rhi::LogLevel::Debug, "Destroyed texture {}", texture.value_);
}

const rhi::gl::Texture* ResourceManager::find_texture(TextureHandle handle) const {
    const auto it = textures_.find(handle.value_);
    return it == textures_.end() ? nullptr : it->second.get();
}

} // namespace vulchovy::render
