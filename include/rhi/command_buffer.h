#pragma once

#include "rhi/barrier.h"
#include "rhi/buffer.h"
#include "rhi/image_view.h"
#include "rhi/pipeline.h"
#include "rhi/rendering_info.h"
#include "rhi/sampler.h"

#include <cstddef>
#include <span>

namespace vulchovy::rhi {

struct ImageBufferCopyRegion {
    std::uint32_t mip_level = 0;
    std::uint32_t array_layer = 0;
    std::int32_t  x = 0;
    std::int32_t  y = 0;
    std::uint32_t width = 1;
    std::uint32_t height = 1;
    std::size_t   buffer_offset_bytes = 0;
};

// One-shot recording. Begin/end rendering pairs can be recorded in a single buffer.
class CommandBuffer {
public:
    virtual ~CommandBuffer() = default;
    CommandBuffer(const CommandBuffer&) = delete;
    CommandBuffer& operator=(const CommandBuffer&) = delete;

    virtual void begin() = 0;
    // Resets a command buffer back to Initial state for reuse while retaining internal capacity.
    virtual void reset() {}
    // Must be called outside begin_rendering()/end_rendering() (Vulkan synchronization2 requirement).
    virtual void pipeline_barrier(const BarrierBatch& barriers) = 0;
    // Must be called outside begin_rendering()/end_rendering().
    virtual void copy_image_to_buffer(const Image& src, Buffer& dst, const ImageBufferCopyRegion& region) = 0;
    // Generates mip levels 1..N-1 from mip 0 for a color image created with mip_levels > 1.
    // Must be called outside begin_rendering()/end_rendering().
    virtual void generate_mipmaps(Image& image) = 0;
    virtual void begin_rendering(RenderingInfo info) = 0;
    virtual void end_rendering() = 0;
    virtual void end() = 0;

    // Binds a compiled graphics pipeline (shaders, vertex layout, raster/depth/blend state).
    virtual void bind_pipeline(GraphicsPipeline& pipeline) = 0;
    // Binds a compiled compute pipeline. Must be called outside begin_rendering()/end_rendering().
    virtual void bind_compute_pipeline(ComputePipeline& pipeline) = 0;
    virtual void set_scissor(std::int32_t x, std::int32_t y, std::uint32_t width, std::uint32_t height) = 0;

    // Binds a uniform buffer range to a numbered binding point.
    // size_bytes = 0 means the whole buffer from offset_bytes.
    virtual void bind_uniform_buffer(std::uint32_t binding, Buffer& buffer, std::size_t offset_bytes = 0, std::size_t size_bytes   = 0) = 0;

    // Schedules an upload of bytes into buffer at the given offset.
    // The copy is deferred: bytes are captured into the command stream
    // and written at submit time, so per-draw data stays correct.
    virtual void update_buffer(Buffer& buffer, std::span<const std::byte> bytes, std::size_t offset_bytes = 0) = 0;

    // Binds an image view + sampler pair to a texture unit / binding slot.
    virtual void bind_sampled_image(std::uint32_t slot, const ImageView& view, const Sampler& sampler) = 0;
    // Binds a storage image view to an image unit (for compute shader imageLoad/imageStore).
    virtual void bind_storage_image(std::uint32_t slot, const ImageView& view) = 0;

    virtual void bind_vertex_buffer(std::uint32_t slot, std::shared_ptr<Buffer> buffer, std::size_t offset_bytes = 0) = 0;
    virtual void bind_index_buffer(std::shared_ptr<Buffer> buffer, IndexType type, std::size_t offset_bytes = 0) = 0;
    virtual void draw(std::uint32_t vertex_count, std::uint32_t first_vertex = 0) = 0;
    virtual void draw_indexed(std::uint32_t index_count, std::uint32_t first_index = 0, std::int32_t  base_vertex  = 0) = 0;
    // Dispatches compute workgroups. Must be called outside begin_rendering()/end_rendering().
    virtual void dispatch(std::uint32_t groups_x, std::uint32_t groups_y, std::uint32_t groups_z) = 0;

protected:
    CommandBuffer() = default;
};

} // namespace vulchovy::rhi
