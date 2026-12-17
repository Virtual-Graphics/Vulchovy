#pragma once

#include "rhi/command_buffer.h"
#include "rhi/vertex_layout.h"

#include <functional>
#include <vector>

namespace vulchovy::rhi::gl {

class FrameBuffer;
class DeviceBuffer;

// GL objects borrowed by draw commands must live through submit on the current context.
class CommandBuffer final : public rhi::CommandBuffer {
public:
    explicit CommandBuffer(const rhi::Device& device) : device_(device) {}
    const rhi::Device& device() const noexcept { return device_; }

    void begin() override;
    void pipeline_barrier(const BarrierBatch& barriers) override;
    void copy_image_to_buffer(const rhi::Image& src, rhi::Buffer& dst,
                              const ImageBufferCopyRegion& region) override;
    void generate_mipmaps(rhi::Image& image) override;
    void begin_rendering(RenderingInfo info) override;
    void end_rendering() override;
    void end() override;

    void bind_pipeline(rhi::GraphicsPipeline& pipeline) override;
    void bind_compute_pipeline(rhi::ComputePipeline& pipeline) override;
    void set_scissor(std::int32_t x, std::int32_t y, std::uint32_t width, std::uint32_t height) override;
    void bind_uniform_buffer(std::uint32_t binding, rhi::Buffer& buffer,
                             std::size_t offset_bytes, std::size_t size_bytes) override;
    void update_buffer(rhi::Buffer& buffer, std::span<const std::byte> bytes,
                       std::size_t offset_bytes) override;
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

    void replay(FrameBuffer& framebuffer);

private:
    enum class State { Initial, Recording, Executable, Submitted };

    struct ReplayState;

    struct BufferBinding {
        std::shared_ptr<DeviceBuffer> buffer;
        std::size_t offset_bytes = 0;
    };

    struct RenderingEnd {
        bool default_framebuffer = false;
        std::uint8_t discard_color_mask = 0; // bit i = color attachment i StoreOp::DontCare
        std::uint8_t color_count = 0;
        bool discard_depth = false;
    };

    void require_rendering() const;
    void record_rendering(RenderingInfo info, bool default_framebuffer);

    const rhi::Device& device_;
    State state_ = State::Initial;
    std::optional<RenderingEnd> rendering_;
    std::optional<std::vector<VertexBinding>> vertex_layout_bindings_;
    PrimitiveTopology topology_ = PrimitiveTopology::Triangles;
    std::vector<BufferBinding> vertex_buffers_;
    BufferBinding index_buffer_;
    IndexType index_type_ = IndexType::Uint32;
    std::vector<std::function<void(ReplayState&)>> commands_;
};

CommandBuffer& require_opengl_command_buffer(rhi::CommandBuffer& commands);

} // namespace vulchovy::rhi::gl
