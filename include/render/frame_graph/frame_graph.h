#pragma once

#include "render/frame_graph/blackboard.h"
#include "render/frame_graph/transient_pool.h"
#include "render/render_context.h"
#include "rhi/barrier.h"
#include "rhi/buffer.h"
#include "rhi/image.h"
#include "rhi/image_view.h"
#include "rhi/rendering_info.h"

#include <cstddef>
#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <type_traits>
#include <utility>

namespace vulchovy::render::fg {

inline constexpr std::uint16_t kInvalidResourceIndex = 0xFFFFu;

using rhi::kAllSubresources;
using rhi::kFirstSubresource;
using rhi::kRemainingArrayLayers;
using rhi::kRemainingMipLevels;
using rhi::subresource_layer;
using rhi::subresource_mip;

// ---------------------------------------------------------------------------
// Strongly typed handles & descriptors
// ---------------------------------------------------------------------------

struct ResourceHandle {
    std::uint16_t index      = kInvalidResourceIndex;
    std::uint16_t generation = 0;

    explicit constexpr operator bool() const noexcept { return index != kInvalidResourceIndex; }
    constexpr bool operator==(const ResourceHandle&) const = default;
};

struct ImageHandle  : ResourceHandle {};
struct BufferHandle : ResourceHandle {};

struct BackbufferHandles {
    ImageHandle color;
    ImageHandle depth;
};

// Transient image descriptor. rhi::ImageUsage is inferred automatically from live passes
// and OR'd with extra_usage.
struct ImageDesc {
    rhi::ImageDimension dimension       = rhi::ImageDimension::D2;
    rhi::ImageFormat    format          = rhi::ImageFormat::RGBA8UNorm;
    rhi::Extent3D       extent          = { 1, 1, 1 };
    std::uint32_t       mip_levels      = 1;
    std::uint32_t       array_layers    = 1;
    std::uint32_t       samples         = 1;
    bool                cube_compatible = false;
    rhi::ImageUsage     extra_usage     = rhi::ImageUsage::None;
};

// Transient buffer descriptor. rhi::BufferUsage is inferred automatically from live passes
// and OR'd with extra_usage.
struct BufferDesc {
    std::size_t       size_bytes  = 0;
    rhi::BufferMemory memory      = rhi::BufferMemory::DeviceLocal;
    rhi::BufferUsage  extra_usage = rhi::BufferUsage::None;
};

class FrameGraph;

// ---------------------------------------------------------------------------
// Setup Builders
// ---------------------------------------------------------------------------

class Builder {
public:
    ImageHandle  create_image(std::string_view name, const ImageDesc& desc);
    BufferHandle create_buffer(std::string_view name, const BufferDesc& desc);

    ImageHandle read(ImageHandle image, rhi::ResourceUsage usage,
                     rhi::ImageSubresourceRange range = kAllSubresources);
    ImageHandle write(ImageHandle image, rhi::ResourceUsage usage,
                      rhi::ImageSubresourceRange range = kAllSubresources);

    BufferHandle read(BufferHandle buffer, rhi::ResourceUsage usage);
    BufferHandle write(BufferHandle buffer, rhi::ResourceUsage usage);

    void set_side_effect(bool value = true);

protected:
    friend class FrameGraph;
    Builder(FrameGraph& graph, std::uint32_t pass_index) noexcept
        : graph_(graph), pass_index_(pass_index) {}

    FrameGraph&   graph_;
    std::uint32_t pass_index_ = 0;
};

// Graphics pass builder with declarative attachments (auto begin_rendering / end_rendering & StoreOp).
class GraphicsBuilder : public Builder {
public:
    ImageHandle write_color(std::uint32_t slot, ImageHandle image,
                            rhi::ColorAttachmentOps ops = {},
                            rhi::ImageSubresourceRange range = kFirstSubresource);

    ImageHandle write_depth(ImageHandle image,
                            rhi::DepthAttachmentOps ops = {},
                            rhi::ImageSubresourceRange range = kFirstSubresource);

    ImageHandle read_depth(ImageHandle image,
                           rhi::ImageSubresourceRange range = kFirstSubresource);

private:
    friend class FrameGraph;
    using Builder::Builder;
};

// ---------------------------------------------------------------------------
// Execute-time Resource Resolver
// ---------------------------------------------------------------------------

class Resources {
public:
    rhi::Image&                   image(ImageHandle handle) const;
    std::shared_ptr<rhi::Image>   image_ptr(ImageHandle handle) const;
    const rhi::ImageView&         sampled_view(ImageHandle handle,
                                               std::optional<rhi::ImageSubresourceRange> range = std::nullopt) const;
    const rhi::ImageView&         image_view(ImageHandle handle, const rhi::ImageViewDesc& desc) const;
    rhi::Buffer&                  buffer(BufferHandle handle) const;
    std::shared_ptr<rhi::Buffer>  buffer_ptr(BufferHandle handle) const;
    const rhi::AttachmentFormats& attachment_formats() const noexcept;

private:
    friend class FrameGraph;
    Resources(const FrameGraph& graph, std::uint32_t pass_index) noexcept
        : graph_(graph), pass_index_(pass_index) {}

    const FrameGraph& graph_;
    std::uint32_t     pass_index_ = 0;
};

// ---------------------------------------------------------------------------
// FrameGraph
// ---------------------------------------------------------------------------

class FrameGraph {
public:
    explicit FrameGraph(TransientPool& pool);
    ~FrameGraph();

    FrameGraph(const FrameGraph&)            = delete;
    FrameGraph& operator=(const FrameGraph&) = delete;

    // ---------- Import ----------
    ImageHandle import_image(std::string_view name, std::shared_ptr<rhi::Image> image,
                             rhi::ResourceUsage initial_usage,
                             rhi::ResourceUsage final_usage = rhi::ResourceUsage::Undefined);

    BackbufferHandles import_backbuffer(std::string_view name, std::uint32_t width, std::uint32_t height);

    BufferHandle import_buffer(std::string_view name, std::shared_ptr<rhi::Buffer> buffer,
                               rhi::ResourceUsage initial_usage,
                               rhi::ResourceUsage final_usage = rhi::ResourceUsage::Undefined);

    // ---------- Pass Registration ----------
    // SetupFn:   void(GraphicsBuilder&, PassData&)  /  void(Builder&, PassData&)
    // ExecuteFn: void(const PassData&, const Resources&, RenderContext&)
    template <typename PassData, typename SetupFn, typename ExecuteFn>
    const PassData& add_graphics_pass(std::string_view name, SetupFn&& setup, ExecuteFn&& execute) {
        return add_pass_impl<PassData, GraphicsBuilder>(true, name,
                                                        std::forward<SetupFn>(setup),
                                                        std::forward<ExecuteFn>(execute));
    }

    // Generic pass for Compute, Transfer/Readback, ImGui, or custom RHI recording.
    template <typename PassData, typename SetupFn, typename ExecuteFn>
    const PassData& add_pass(std::string_view name, SetupFn&& setup, ExecuteFn&& execute) {
        return add_pass_impl<PassData, Builder>(false, name,
                                                std::forward<SetupFn>(setup),
                                                std::forward<ExecuteFn>(execute));
    }

    // ---------- Compile / Execute / Lifecycle ----------
    void compile();
    void execute(RenderContext& ctx);
    void reset();

    // ---------- Introspection & Debugging ----------
    std::string dump_graphviz() const;
    std::size_t pass_count() const noexcept;
    std::size_t live_pass_count() const noexcept;
    bool        is_pass_live(std::string_view name) const noexcept;

private:
    friend class Builder;
    friend class GraphicsBuilder;
    friend class Resources;
    friend struct PassNode;

    struct PassCallback {
        virtual ~PassCallback() = default;
        virtual void invoke(const Resources& resources, RenderContext& ctx) = 0;
    };

    template <typename PassData, typename ExecuteFn>
    struct TypedPassCallback final : PassCallback {
        explicit TypedPassCallback(ExecuteFn&& fn) : execute(std::forward<ExecuteFn>(fn)) {}
        void invoke(const Resources& resources, RenderContext& ctx) override { execute(data, resources, ctx); }

        ExecuteFn execute;
        PassData  data{};
    };

    struct Impl;

    template <typename PassData, typename BuilderT, typename SetupFn, typename ExecuteFn>
    const PassData& add_pass_impl(bool is_graphics, std::string_view name, SetupFn&& setup, ExecuteFn&& execute) {
        auto callback = std::make_unique<TypedPassCallback<PassData, std::decay_t<ExecuteFn>>>(
            std::forward<ExecuteFn>(execute));
        PassData& data = callback->data;

        const std::uint32_t pass_index = register_pass(is_graphics, name, std::move(callback));
        BuilderT builder(*this, pass_index);
        setup(builder, data);
        return data;
    }

    std::uint32_t register_pass(bool is_graphics, std::string_view name, std::unique_ptr<PassCallback> callback);

    ImageHandle  create_image_internal(std::string_view name, const ImageDesc& desc);
    BufferHandle create_buffer_internal(std::string_view name, const BufferDesc& desc);
    ImageHandle  declare_image_access(std::uint32_t pass_index, ImageHandle image, rhi::ResourceUsage usage,
                                      rhi::ImageSubresourceRange range, bool is_write_call);
    BufferHandle declare_buffer_access(std::uint32_t pass_index, BufferHandle buffer, rhi::ResourceUsage usage,
                                       bool is_write_call);
    void         declare_color_attachment(std::uint32_t pass_index, std::uint32_t slot, ImageHandle image,
                                          rhi::ColorAttachmentOps ops, rhi::ImageSubresourceRange range);
    void         declare_depth_attachment(std::uint32_t pass_index, ImageHandle image,
                                          rhi::DepthAttachmentOps ops, rhi::ImageSubresourceRange range,
                                          bool read_only);
    void         set_pass_side_effect(std::uint32_t pass_index, bool value);

    std::shared_ptr<rhi::Image>     resolve_image(std::uint32_t pass_index, ImageHandle handle) const;
    std::shared_ptr<rhi::ImageView> resolve_sampled_view(std::uint32_t pass_index, ImageHandle handle,
                                                         std::optional<rhi::ImageSubresourceRange> range) const;
    std::shared_ptr<rhi::ImageView> resolve_image_view(std::uint32_t pass_index, ImageHandle handle,
                                                       const rhi::ImageViewDesc& desc) const;
    std::shared_ptr<rhi::Buffer>    resolve_buffer(std::uint32_t pass_index, BufferHandle handle) const;
    const rhi::AttachmentFormats&   resolve_attachment_formats(std::uint32_t pass_index) const noexcept;

    std::unique_ptr<Impl> impl_;
};

} // namespace vulchovy::render::fg
