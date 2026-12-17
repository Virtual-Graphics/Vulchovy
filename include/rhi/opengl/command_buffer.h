#pragma once

#include "rhi/command_buffer.h"
#include "rhi/vertex_layout.h"

#include <cstddef>
#include <cstdint>
#include <glad/glad.h>
#include <memory>
#include <optional>
#include <variant>
#include <vector>

namespace vulchovy::rhi::gl {

class DeviceBuffer;
class FrameBuffer;
class GraphicsPipeline;
class ComputePipeline;
class VertexArray;

// Persistent VAO + cached vertex attribute layout owned by gl::Device and reused across frames.
struct VertexArrayCache {
    VertexArrayCache();
    ~VertexArrayCache();
    VertexArrayCache(const VertexArrayCache&) = delete;
    VertexArrayCache& operator=(const VertexArrayCache&) = delete;

    std::unique_ptr<VertexArray>       vao;
    std::vector<rhi::VertexAttribute>  attributes;
    std::vector<std::uint32_t>         enabled_locations;
};

// Flat, zero-allocation-per-draw command buffer.
// GL objects borrowed by draw commands must live through submit on the current context.
class CommandBuffer final : public rhi::CommandBuffer {
public:
    explicit CommandBuffer(const rhi::Device& device) : device_(device) {}
    const rhi::Device& device() const noexcept { return device_; }

    void begin() override;
    void reset() override;
    void pipeline_barrier(const BarrierBatch& barriers) override;
    void copy_image_to_buffer(const Image& src, Buffer& dst,
                              const ImageBufferCopyRegion& region) override;
    void generate_mipmaps(Image& image) override;
    void begin_rendering(RenderingInfo info) override;
    void end_rendering() override;
    void end() override;

    void bind_pipeline(rhi::GraphicsPipeline& pipeline) override;
    void bind_compute_pipeline(rhi::ComputePipeline& pipeline) override;
    void set_scissor(std::int32_t x, std::int32_t y, std::uint32_t width, std::uint32_t height) override;
    void bind_uniform_buffer(std::uint32_t binding, rhi::Buffer& buffer,
                             std::size_t offset_bytes = 0, std::size_t size_bytes = 0) override;
    void update_buffer(rhi::Buffer& buffer, std::span<const std::byte> bytes,
                       std::size_t offset_bytes = 0) override;
    void bind_sampled_image(std::uint32_t slot, const rhi::ImageView& view,
                            const rhi::Sampler& sampler) override;
    void bind_storage_image(std::uint32_t slot, const rhi::ImageView& view) override;
    void bind_vertex_buffer(std::uint32_t slot, std::shared_ptr<rhi::Buffer> buffer,
                            std::size_t offset_bytes = 0) override;
    void bind_index_buffer(std::shared_ptr<rhi::Buffer> buffer, IndexType type,
                           std::size_t offset_bytes = 0) override;
    void draw(std::uint32_t vertex_count, std::uint32_t first_vertex = 0) override;
    void draw_indexed(std::uint32_t index_count, std::uint32_t first_index = 0,
                      std::int32_t base_vertex = 0) override;
    void dispatch(std::uint32_t groups_x, std::uint32_t groups_y, std::uint32_t groups_z) override;

    void replay(FrameBuffer& framebuffer, VertexArrayCache& vao_cache);

private:
    enum class State { Initial, Recording, Executable, Submitted };

    struct ReplayState;

    struct BufferBinding {
        const DeviceBuffer* buffer = nullptr;
        std::size_t offset_bytes   = 0;
    };

    struct RenderingEnd {
        bool default_framebuffer = false;
        std::uint8_t discard_color_mask = 0; // bit i = color attachment i StoreOp::DontCare
        std::uint8_t color_count = 0;
        bool discard_depth = false;
    };

    struct CmdMemoryBarrier { GLbitfield bits; };
    struct CmdCopyImageToBuffer {
        GLuint src_texture;
        GLuint dst_buffer;
        std::int32_t mip_level;
        std::int32_t x;
        std::int32_t y;
        std::int32_t array_layer;
        std::int32_t width;
        std::int32_t height;
        GLenum pixel_format;
        GLenum pixel_type;
        std::size_t dst_size;
        std::size_t dst_offset;
    };
    struct CmdGenerateMipmaps { GLuint texture; };
    struct CmdBeginRendering { std::uint32_t info_index; bool default_framebuffer; };
    struct CmdEndRendering { RenderingEnd end; };
    struct CmdBindGraphicsPipeline { const GraphicsPipeline* pipeline; };
    struct CmdBindComputePipeline { const ComputePipeline* pipeline; };
    struct CmdSetScissor { std::int32_t x; std::int32_t y; std::uint32_t width; std::uint32_t height; };
    struct CmdBindUniformBuffer { std::uint32_t binding; GLuint buffer; std::size_t offset; std::size_t range; };
    struct CmdUpdateBuffer { DeviceBuffer* buffer; std::uint32_t src_offset; std::uint32_t size; std::size_t dst_offset; };
    struct CmdBindSampledImage { std::uint32_t slot; GLuint texture; GLuint sampler; };
    struct CmdBindStorageImage { std::uint32_t slot; GLuint texture; GLboolean layered; GLenum internal_format; };
    struct CmdBindVertexBuffer { std::uint32_t slot; GLuint buffer; std::size_t offset; };
    struct CmdBindIndexBuffer { GLuint buffer; };
    struct CmdDraw { GLenum primitive; std::uint32_t first_vertex; std::uint32_t vertex_count; };
    struct CmdDrawIndexed {
        GLenum primitive;
        GLenum index_type;
        std::uint32_t index_count;
        std::int32_t base_vertex;
        std::size_t index_offset;
    };
    struct CmdDispatch { std::uint32_t groups_x; std::uint32_t groups_y; std::uint32_t groups_z; };

    using Command = std::variant<
        CmdMemoryBarrier,
        CmdCopyImageToBuffer,
        CmdGenerateMipmaps,
        CmdBeginRendering,
        CmdEndRendering,
        CmdBindGraphicsPipeline,
        CmdBindComputePipeline,
        CmdSetScissor,
        CmdBindUniformBuffer,
        CmdUpdateBuffer,
        CmdBindSampledImage,
        CmdBindStorageImage,
        CmdBindVertexBuffer,
        CmdBindIndexBuffer,
        CmdDraw,
        CmdDrawIndexed,
        CmdDispatch
    >;

    void require_rendering() const;
    void record_rendering(RenderingInfo info, bool default_framebuffer);
    void clear_recorded_data() noexcept;
    void retain_buffer(const std::shared_ptr<DeviceBuffer>& buffer);

    const rhi::Device& device_;
    State state_ = State::Initial;
    std::optional<RenderingEnd> rendering_;
    const GraphicsPipeline* current_pipeline_ = nullptr;
    PrimitiveTopology topology_ = PrimitiveTopology::Triangles;
    std::vector<BufferBinding> vertex_buffers_;
    BufferBinding index_buffer_;
    IndexType index_type_ = IndexType::Uint32;

    std::vector<Command> commands_;
    std::vector<RenderingInfo> renderings_;
    std::vector<std::byte> update_bytes_;
    std::vector<std::shared_ptr<DeviceBuffer>> retained_buffers_;
    const DeviceBuffer* last_retained_buffer_ = nullptr;
};

CommandBuffer& require_opengl_command_buffer(rhi::CommandBuffer& commands);

} // namespace vulchovy::rhi::gl
