#pragma once

#include "render/frame_graph/blackboard.h"
#include "render/frame_graph/builder.h"
#include "render/frame_graph/linear_arena.h"
#include "render/frame_graph/resources.h"
#include "render/frame_graph/transient_pool.h"
#include "render/frame_graph/types.h"
#include "render/render_context.h"

#include <cstddef>
#include <cstdint>
#include <memory>
#include <string>
#include <string_view>
#include <type_traits>
#include <utility>

namespace vulchovy::render::fg {

class FrameGraph {
public:
    explicit FrameGraph(TransientPool& pool);
    ~FrameGraph();

    FrameGraph(const FrameGraph&)            = delete;
    FrameGraph& operator=(const FrameGraph&) = delete;

    // ---------- Import / Export ----------
    ImageHandle import_image(std::string_view name, std::shared_ptr<rhi::Image> image,
                             rhi::ResourceUsage initial_usage,
                             rhi::ResourceUsage final_usage = rhi::ResourceUsage::Undefined);

    ImageHandle import_image(std::string_view name, const PersistentImage& persistent,
                             rhi::ResourceUsage final_usage = rhi::ResourceUsage::Undefined);

    // Imports the host window's default framebuffer (OpenGL window_output today; Vulkan swapchain tomorrow).
    BackbufferHandles import_backbuffer(std::string_view name, std::uint32_t width, std::uint32_t height);

    BufferHandle import_buffer(std::string_view name, std::shared_ptr<rhi::Buffer> buffer,
                               rhi::ResourceUsage initial_usage,
                               rhi::ResourceUsage final_usage = rhi::ResourceUsage::Undefined);

    // Extracts a transient image out of the pool at frame end into out_target (zero-copy persistence).
    // Automatically marks the producing chain as live (prevents culling) and transitions to final_usage.
    void export_image(ImageHandle image, PersistentImage& out_target, rhi::ResourceUsage final_usage);

    // ---------- Pass Registration ----------
    // SetupFn:   void(GraphicsBuilder&, PassData&)  /  void(Builder&, PassData&)
    // ExecuteFn: void(const PassData&, const Resources&, RenderContext&)
    template <typename PassData, typename SetupFn, typename ExecuteFn>
    const PassData& add_graphics_pass(std::string_view name, SetupFn&& setup, ExecuteFn&& execute) {
        return add_pass_impl<PassData, GraphicsBuilder>(PassType::Graphics, name,
                                                        std::forward<SetupFn>(setup),
                                                        std::forward<ExecuteFn>(execute));
    }

    template <typename PassData, typename SetupFn, typename ExecuteFn>
    const PassData& add_compute_pass(std::string_view name, SetupFn&& setup, ExecuteFn&& execute) {
        return add_pass_impl<PassData, Builder>(PassType::Compute, name,
                                                std::forward<SetupFn>(setup),
                                                std::forward<ExecuteFn>(execute));
    }

    template <typename PassData, typename SetupFn, typename ExecuteFn>
    const PassData& add_transfer_pass(std::string_view name, SetupFn&& setup, ExecuteFn&& execute) {
        return add_pass_impl<PassData, Builder>(PassType::Transfer, name,
                                                std::forward<SetupFn>(setup),
                                                std::forward<ExecuteFn>(execute));
    }

    template <typename PassData, typename SetupFn, typename ExecuteFn>
    const PassData& add_custom_pass(std::string_view name, SetupFn&& setup, ExecuteFn&& execute) {
        return add_pass_impl<PassData, Builder>(PassType::Custom, name,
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

    using ExecuteTrampoline = void (*)(void* fn_storage, const void* pass_data,
                                       const Resources& resources, RenderContext& ctx);

    struct Impl;

    template <typename PassData, typename BuilderT, typename SetupFn, typename ExecuteFn>
    const PassData& add_pass_impl(PassType type, std::string_view name, SetupFn&& setup, ExecuteFn&& execute) {
        using DecayedExec = std::decay_t<ExecuteFn>;
        PassData*    data = arena_.create<PassData>();
        DecayedExec* fn   = arena_.create<DecayedExec>(std::forward<ExecuteFn>(execute));

        const ExecuteTrampoline trampoline = [](void* fn_storage, const void* pass_data,
                                                const Resources& resources, RenderContext& ctx) {
            (*static_cast<DecayedExec*>(fn_storage))(*static_cast<const PassData*>(pass_data), resources, ctx);
        };

        const std::uint32_t pass_index = register_pass(type, name, data, fn, trampoline);
        BuilderT builder(*this, pass_index);
        setup(builder, *data);
        return *data;
    }

    std::uint32_t register_pass(PassType type, std::string_view name, const void* pass_data,
                                void* fn_storage, ExecuteTrampoline trampoline);

    // Builder internal hooks
    ImageHandle  create_image_internal(std::uint32_t pass_index, std::string_view name, const ImageDesc& desc);
    BufferHandle create_buffer_internal(std::uint32_t pass_index, std::string_view name, const BufferDesc& desc);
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

    // Resources internal hooks
    std::shared_ptr<rhi::Image>     resolve_image(std::uint32_t pass_index, ImageHandle handle) const;
    std::shared_ptr<rhi::ImageView> resolve_sampled_view(std::uint32_t pass_index, ImageHandle handle,
                                                         std::optional<rhi::ImageSubresourceRange> range) const;
    std::shared_ptr<rhi::ImageView> resolve_image_view(std::uint32_t pass_index, ImageHandle handle,
                                                       const rhi::ImageViewDesc& desc) const;
    std::shared_ptr<rhi::Buffer>    resolve_buffer(std::uint32_t pass_index, BufferHandle handle) const;
    const rhi::AttachmentFormats&   resolve_attachment_formats(std::uint32_t pass_index) const noexcept;

    LinearArena           arena_;
    std::unique_ptr<Impl> impl_;
};

} // namespace vulchovy::render::fg
