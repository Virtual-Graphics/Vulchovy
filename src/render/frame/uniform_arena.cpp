#include "render/frame/uniform_arena.h"

#include "rhi/device.h"

#include <cstring>
#include <stdexcept>

namespace vulchovy::render {

UniformArena::UniformArena(rhi::Device& device)
    : device_(&device), alignment_(device.limits().uniform_buffer_offset_alignment)
{
    if (alignment_ == 0 || (alignment_ & (alignment_ - 1)) != 0 || alignment_ > kChunkSize) {
        throw std::invalid_argument("Uniform offset alignment must be a power of two within a chunk");
    }
}

UniformArena::UniformArena(UniformArena&&) noexcept = default;
UniformArena::~UniformArena() = default;

UniformAllocation UniformArena::allocate(std::span<const std::byte> bytes) {
    if (bytes.empty() || bytes.size() > kChunkSize) {
        throw std::invalid_argument("Uniform allocation must be non-empty and fit in one chunk");
    }

    std::size_t offset = (offset_ + alignment_ - 1) & ~(alignment_ - 1);
    if (current_ < chunks_.size() && offset + bytes.size() > kChunkSize) {
        ++current_;
        offset = 0;
    }
    if (current_ == chunks_.size()) {
        chunks_.push_back(device_->create_buffer({ .size_bytes = kChunkSize,
                                                   .usage      = rhi::BufferUsage::Uniform,
                                                   .memory     = rhi::BufferMemory::HostVisible }));
        offset = 0;
    }

    auto& chunk = *chunks_[current_];
    std::memcpy(chunk.mapped().data() + offset, bytes.data(), bytes.size());
    offset_ = offset + bytes.size();
    return { &chunk, offset, bytes.size() };
}

void UniformArena::reset() noexcept {
    current_ = 0;
    offset_  = 0;
}

} // namespace vulchovy::render
