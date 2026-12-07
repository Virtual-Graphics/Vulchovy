#pragma once

#include "render/frame_graph/blackboard.h"
#include "render/frame_graph/builder.h"
#include "render/frame_graph/transient_pool.h"
#include "render/render_context.h"

#include <cstddef>
#include <cstdint>
#include <limits>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <type_traits>
#include <utility>
#include <vector>

namespace vulchovy::render::fg {

class Compiler;
class FrameGraph;

// Execute-time resource accessor scoped to the currently running pass.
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

namespace detail {

inline constexpr std::uint32_t kInvalidPass = std::numeric_limits<std::uint32_t>::max();

enum class ResourceOrigin : std::uint8_t { Transient = 0, Imported, Backbuffer };

struct PassCallback {
    virtual ~PassCallback() = default;
    virtual void invoke(const Resources& resources, RenderContext& ctx) = 0;
};

struct VirtualImage {
    std::string                 name;
    ImageDesc                   desc;
    ResourceOrigin              origin         = ResourceOrigin::Transient;
    rhi::ImageUsage             inferred_usage = rhi::ImageUsage::None;
    rhi::ResourceUsage          initial_usage  = rhi::ResourceUsage::Undefined;
    rhi::ResourceUsage          final_usage    = rhi::ResourceUsage::Undefined;
    std::uint32_t               first_pass     = kInvalidPass;
    std::uint32_t               last_pass      = kInvalidPass;
    bool                        live           = false;
    std::shared_ptr<rhi::Image> physical;
};

struct VirtualBuffer {
    std::string                  name;
    BufferDesc                   desc;
    ResourceOrigin               origin         = ResourceOrigin::Transient;
    rhi::BufferUsage             inferred_usage = rhi::BufferUsage::None;
    rhi::ResourceUsage           initial_usage  = rhi::ResourceUsage::Undefined;
    rhi::ResourceUsage           final_usage    = rhi::ResourceUsage::Undefined;
    std::uint32_t                first_pass     = kInvalidPass;
    std::uint32_t                last_pass      = kInvalidPass;
    bool                         live           = false;
    std::shared_ptr<rhi::Buffer> physical;
};

struct ImageAccess {
    ImageHandle                handle;
    rhi::ResourceUsage         usage    = rhi::ResourceUsage::Undefined;
    rhi::ImageSubresourceRange range{};
    bool                       is_write = false;
};

struct BufferAccess {
    BufferHandle       handle;
    rhi::ResourceUsage usage    = rhi::ResourceUsage::Undefined;
    bool               is_write = false;
};

struct ColorAttachmentDecl {
    std::uint32_t              slot = 0;
    ImageHandle                handle;
    rhi::ColorAttachmentOps    ops;
    rhi::ImageSubresourceRange range{};
};

struct DepthAttachmentDecl {
    ImageHandle                handle;
    rhi::DepthAttachmentOps    ops;
    rhi::ImageSubresourceRange range{};
    bool                       read_only = false;
};

struct PassNode {
    std::uint32_t                      id          = 0;
    bool                               is_graphics = false;
    std::string                        name;
    std::unique_ptr<PassCallback>      callback;
    bool                               side_effect = false;
    bool                               live        = false;
    std::uint32_t                      exec_order  = kInvalidPass;

    std::vector<ImageAccess>           image_accesses;
    std::vector<BufferAccess>          buffer_accesses;
    std::vector<ColorAttachmentDecl>   color_attachments;
    std::optional<DepthAttachmentDecl> depth_attachment;
    std::vector<std::uint32_t>         dependencies;

    std::vector<rhi::ImageBarrier>     pre_image_barriers;
    std::vector<rhi::BufferBarrier>    pre_buffer_barriers;
    rhi::RenderingInfo                 rendering_info;
    rhi::AttachmentFormats             attachment_formats;
};

} // namespace detail

class FrameGraph {
public:
    explicit FrameGraph(TransientPool& pool) noexcept : pool_(pool) {}
    ~FrameGraph() = default;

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
    template <typename PassData, typename SetupFn, typename ExecuteFn>
    const PassData& add_graphics_pass(std::string_view name, SetupFn&& setup, ExecuteFn&& execute) {
        return add_pass_impl<PassData, GraphicsBuilder>(true, name,
                                                        std::forward<SetupFn>(setup),
                                                        std::forward<ExecuteFn>(execute));
    }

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
    std::size_t pass_count() const noexcept { return passes_.size(); }
    std::size_t live_pass_count() const noexcept { return compiled_passes_.size(); }
    bool        is_pass_live(std::string_view name) const noexcept;

private:
    friend class Builder;
    friend class GraphicsBuilder;
    friend class Resources;
    friend class Compiler;

    template <typename PassData, typename ExecuteFn>
    struct TypedCallback final : detail::PassCallback {
        explicit TypedCallback(ExecuteFn&& fn) : execute(std::forward<ExecuteFn>(fn)) {}
        void invoke(const Resources& resources, RenderContext& ctx) override { execute(data, resources, ctx); }

        ExecuteFn execute;
        PassData  data{};
    };

    template <typename PassData, typename BuilderT, typename SetupFn, typename ExecuteFn>
    const PassData& add_pass_impl(bool is_graphics, std::string_view name, SetupFn&& setup, ExecuteFn&& execute) {
        auto cb        = std::make_unique<TypedCallback<PassData, std::decay_t<ExecuteFn>>>(std::forward<ExecuteFn>(execute));
        PassData& data = cb->data;

        const std::uint32_t pass_index = register_pass(is_graphics, name, std::move(cb));
        BuilderT builder(*this, pass_index);
        setup(builder, data);
        return data;
    }

    std::uint32_t register_pass(bool is_graphics, std::string_view name,
                                std::unique_ptr<detail::PassCallback> callback);

    detail::VirtualImage&       require_image(ImageHandle handle);
    const detail::VirtualImage& require_image(ImageHandle handle) const;
    detail::VirtualBuffer&      require_buffer(BufferHandle handle);
    const detail::VirtualBuffer& require_buffer(BufferHandle handle) const;
    rhi::ImageSubresourceRange  normalize_range(const detail::VirtualImage& img,
                                                rhi::ImageSubresourceRange range) const;

    TransientPool&                      pool_;
    std::uint16_t                       generation_ = 1;
    bool                                compiled_   = false;
    std::vector<detail::VirtualImage>   images_;
    std::vector<detail::VirtualBuffer>  buffers_;
    std::vector<detail::PassNode>       passes_;
    std::vector<std::uint32_t>          compiled_passes_;
    std::vector<rhi::ImageBarrier>      epilogue_image_barriers_;
    std::vector<rhi::BufferBarrier>     epilogue_buffer_barriers_;
};

} // namespace vulchovy::render::fg
