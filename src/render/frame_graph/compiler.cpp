#include "render/frame_graph/frame_graph.h"
#include "frame_graph_internal.h"

#include <algorithm>
#include <functional>
#include <optional>
#include <queue>
#include <stdexcept>
#include <unordered_map>
#include <utility>
#include <vector>

namespace vulchovy::render::fg {
namespace {

struct RawSubresourceTransition {
    std::uint32_t      mip     = 0;
    std::uint32_t      layer   = 0;
    rhi::ResourceUsage before  = rhi::ResourceUsage::Undefined;
    rhi::ResourceUsage after   = rhi::ResourceUsage::Undefined;
    bool               discard = false;
};

struct PhysicalSubState {
    rhi::ResourceUsage usage            = rhi::ResourceUsage::Undefined;
    std::uint16_t      owner_virtual_id = kInvalidResourceIndex;
};

void coalesce_image_barriers(const rhi::Image* image,
                             std::vector<RawSubresourceTransition>& transitions,
                             std::vector<rhi::ImageBarrier>& out) {
    if (transitions.empty()) return;

    // 1. Merge contiguous mips within each layer.
    std::sort(transitions.begin(), transitions.end(), [](const RawSubresourceTransition& a, const RawSubresourceTransition& b) {
        if (a.layer != b.layer) return a.layer < b.layer;
        return a.mip < b.mip;
    });

    struct MipSpan {
        std::uint32_t      base_mip  = 0;
        std::uint32_t      mip_count = 1;
        std::uint32_t      layer     = 0;
        rhi::ResourceUsage before    = rhi::ResourceUsage::Undefined;
        rhi::ResourceUsage after     = rhi::ResourceUsage::Undefined;
        bool               discard   = false;
    };

    std::vector<MipSpan> spans;
    spans.reserve(transitions.size());
    for (const auto& t : transitions) {
        if (!spans.empty()) {
            auto& back = spans.back();
            if (back.layer == t.layer &&
                back.base_mip + back.mip_count == t.mip &&
                back.before == t.before &&
                back.after == t.after &&
                back.discard == t.discard) {
                ++back.mip_count;
                continue;
            }
        }
        spans.push_back(MipSpan{ t.mip, 1, t.layer, t.before, t.after, t.discard });
    }

    // 2. Merge contiguous layers sharing identical mip span and transition parameters.
    std::sort(spans.begin(), spans.end(), [](const MipSpan& a, const MipSpan& b) {
        if (a.base_mip != b.base_mip)   return a.base_mip < b.base_mip;
        if (a.mip_count != b.mip_count) return a.mip_count < b.mip_count;
        if (a.before != b.before)       return a.before < b.before;
        if (a.after != b.after)         return a.after < b.after;
        if (a.discard != b.discard)     return a.discard < b.discard;
        return a.layer < b.layer;
    });

    for (const auto& s : spans) {
        if (!out.empty()) {
            auto& back = out.back();
            if (back.image == image &&
                back.range.base_mip_level == s.base_mip &&
                back.range.mip_level_count == s.mip_count &&
                back.range.base_array_layer + back.range.array_layer_count == s.layer &&
                back.before == s.before &&
                back.after == s.after &&
                back.discard == s.discard) {
                ++back.range.array_layer_count;
                continue;
            }
        }
        out.push_back(rhi::ImageBarrier{
            .image   = image,
            .range   = { s.base_mip, s.mip_count, s.layer, 1 },
            .before  = s.before,
            .after   = s.after,
            .discard = s.discard,
        });
    }
}

rhi::ImageDesc to_rhi_image_desc(const VirtualImage& v) {
    return rhi::ImageDesc{
        .dimension       = v.desc.dimension,
        .format          = v.desc.format,
        .extent          = v.desc.extent,
        .mip_levels      = v.desc.mip_levels,
        .array_layers    = v.desc.array_layers,
        .samples         = v.desc.samples,
        .usage           = v.inferred_usage | v.desc.extra_usage,
        .cube_compatible = v.desc.cube_compatible,
        .debug_name      = v.name,
    };
}

rhi::BufferDesc to_rhi_buffer_desc(const VirtualBuffer& v) {
    return rhi::BufferDesc{
        .size_bytes = v.desc.size_bytes,
        .usage      = v.inferred_usage | v.desc.extra_usage,
        .memory     = v.desc.memory,
    };
}

// Stage 1: Stable Kahn topological sort (min-heap preserves declaration order for independent passes).
} // namespace

std::vector<std::uint32_t> FrameGraph::Impl::topological_sort() const {
    const std::size_t pass_count = passes.size();
    std::vector<std::uint32_t> in_degree(pass_count, 0);
    std::vector<std::vector<std::uint32_t>> dependents(pass_count);
    for (const auto& pass : passes) {
        in_degree[pass.id] = static_cast<std::uint32_t>(pass.dependencies.size());
        for (const std::uint32_t pred : pass.dependencies) {
            dependents[pred].push_back(pass.id);
        }
    }

    std::priority_queue<std::uint32_t, std::vector<std::uint32_t>, std::greater<std::uint32_t>> ready;
    for (std::uint32_t i = 0; i < pass_count; ++i) {
        if (in_degree[i] == 0) ready.push(i);
    }

    std::vector<std::uint32_t> topo_order;
    topo_order.reserve(pass_count);
    while (!ready.empty()) {
        const std::uint32_t curr = ready.top();
        ready.pop();
        topo_order.push_back(curr);
        for (const std::uint32_t next : dependents[curr]) {
            if (--in_degree[next] == 0) ready.push(next);
        }
    }

    if (topo_order.size() != pass_count) {
        throw std::logic_error("Cycle detected in FrameGraph pass dependencies");
    }
    return topo_order;
}

// Stage 2: Backward dead-pass culling starting from side-effect & external-writing roots.
void FrameGraph::Impl::cull_dead_passes(const std::vector<std::uint32_t>& topo_order) {
    std::queue<std::uint32_t> live_queue;
    auto mark_live = [&](std::uint32_t pass_id) {
        if (!passes[pass_id].live) {
            passes[pass_id].live = true;
            live_queue.push(pass_id);
        }
    };

    for (const auto& pass : passes) {
        if (pass.side_effect) {
            mark_live(pass.id);
            continue;
        }
        bool writes_external = false;
        for (const auto& acc : pass.image_accesses) {
            if (!acc.is_write) continue;
            const auto& v = images[acc.handle.index];
            if (v.origin != ResourceOrigin::Transient || v.export_target != nullptr) {
                writes_external = true;
                break;
            }
        }
        if (!writes_external) {
            for (const auto& acc : pass.buffer_accesses) {
                if (!acc.is_write) continue;
                if (buffers[acc.handle.index].origin != ResourceOrigin::Transient) {
                    writes_external = true;
                    break;
                }
            }
        }
        if (writes_external) mark_live(pass.id);
    }

    while (!live_queue.empty()) {
        const std::uint32_t curr = live_queue.front();
        live_queue.pop();
        for (const std::uint32_t pred : passes[curr].dependencies) {
            mark_live(pred);
        }
    }

    compiled_passes.clear();
    for (const std::uint32_t id : topo_order) {
        if (passes[id].live) {
            passes[id].exec_order = static_cast<std::uint32_t>(compiled_passes.size());
            compiled_passes.push_back(id);
        }
    }
}

// Stage 3: Resource lifetime intervals & automatic ImageUsage / BufferUsage deduction.
void FrameGraph::Impl::analyze_lifetimes() {
    for (std::uint32_t exec_idx = 0; exec_idx < compiled_passes.size(); ++exec_idx) {
        const auto& pass = passes[compiled_passes[exec_idx]];
        for (const auto& acc : pass.image_accesses) {
            auto& v = images[acc.handle.index];
            v.live  = true;
            if (v.first_pass == kInvalidPass) v.first_pass = exec_idx;
            v.last_pass      = exec_idx;
            v.inferred_usage = v.inferred_usage | rhi::usage_to_image_usage(acc.usage);
        }
        for (const auto& acc : pass.buffer_accesses) {
            auto& v = buffers[acc.handle.index];
            v.live  = true;
            if (v.first_pass == kInvalidPass) v.first_pass = exec_idx;
            v.last_pass      = exec_idx;
            v.inferred_usage = v.inferred_usage | rhi::usage_to_buffer_usage(acc.usage);
        }
    }

    for (std::uint16_t i = 0; i < images.size(); ++i) {
        const auto& v = images[i];
        if (!v.live || v.origin != ResourceOrigin::Transient) continue;
        passes[compiled_passes[v.first_pass]].realize_images.push_back(i);
        passes[compiled_passes[v.last_pass]].release_images.push_back(i);
    }
    for (std::uint16_t i = 0; i < buffers.size(); ++i) {
        const auto& v = buffers[i];
        if (!v.live || v.origin != ResourceOrigin::Transient) continue;
        passes[compiled_passes[v.first_pass]].realize_buffers.push_back(i);
        passes[compiled_passes[v.last_pass]].release_buffers.push_back(i);
    }
}

// Stage 4: Transient resource pooling & intra-frame object-level aliasing.
void FrameGraph::Impl::allocate_transients() {
    std::unordered_map<const rhi::Image*, std::uint16_t> seen_physical_images;
    for (std::uint32_t exec_idx = 0; exec_idx < compiled_passes.size(); ++exec_idx) {
        auto& pass = passes[compiled_passes[exec_idx]];

        for (const std::uint16_t img_idx : pass.realize_images) {
            auto& v       = images[img_idx];
            auto acquired = pool.acquire_image(to_rhi_image_desc(v));
            v.physical_image = std::move(acquired.image);
            if (seen_physical_images.contains(v.physical_image.get())) {
                v.aliased_in_frame = true;
            }
            seen_physical_images[v.physical_image.get()] = img_idx;
        }
        for (const std::uint16_t buf_idx : pass.realize_buffers) {
            auto& v       = buffers[buf_idx];
            auto acquired = pool.acquire_buffer(to_rhi_buffer_desc(v));
            v.physical_buffer = std::move(acquired.buffer);
        }

        // Release transient resources whose lifetime ends at this pass (enabling intra-frame aliasing).
        // Exported transient images are detached from the pool so ownership moves to export_target.
        for (const std::uint16_t img_idx : pass.release_images) {
            auto& v = images[img_idx];
            if (v.export_target == nullptr) {
                pool.release_image(v.physical_image);
            }
        }
        for (const std::uint16_t buf_idx : pass.release_buffers) {
            pool.release_buffer(buffers[buf_idx].physical_buffer);
        }
    }
}

void FrameGraph::Impl::build_graphics_rendering_info(PassNode& pass, std::uint32_t exec_idx) {
    if (pass.color_attachments.empty() && !pass.depth_attachment.has_value()) {
        throw std::logic_error("Graphics pass '" + pass.name + "' must declare at least one color or depth attachment");
    }

    std::sort(pass.color_attachments.begin(), pass.color_attachments.end(),
              [](const ColorAttachmentDecl& a, const ColorAttachmentDecl& b) { return a.slot < b.slot; });

    for (std::size_t i = 0; i < pass.color_attachments.size(); ++i) {
        if (pass.color_attachments[i].slot != i) {
            throw std::logic_error("Graphics pass '" + pass.name + "' color attachment slots must be contiguous starting at 0");
        }
    }

    bool any_backbuffer = false;
    bool any_offscreen  = false;
    for (const auto& c : pass.color_attachments) {
        if (images[c.handle.index].origin == ResourceOrigin::Backbuffer) any_backbuffer = true;
        else any_offscreen = true;
    }
    if (pass.depth_attachment) {
        if (images[pass.depth_attachment->handle.index].origin == ResourceOrigin::Backbuffer) any_backbuffer = true;
        else any_offscreen = true;
    }
    if (any_backbuffer && any_offscreen) {
        throw std::logic_error("Graphics pass '" + pass.name + "' cannot mix window backbuffer and offscreen attachments");
    }

    rhi::RenderingInfo info;
    info.debug_name    = pass.name;
    info.window_output = any_backbuffer;

    rhi::AttachmentFormats formats;
    std::uint32_t expected_w       = 0;
    std::uint32_t expected_h       = 0;
    std::uint32_t expected_samples = 0;

    auto check_extent = [&](const VirtualImage& img, const rhi::ImageSubresourceRange& range) {
        const auto w = std::max(1u, img.desc.extent.width >> range.base_mip_level);
        const auto h = std::max(1u, img.desc.extent.height >> range.base_mip_level);
        if (expected_w == 0) {
            expected_w       = w;
            expected_h       = h;
            expected_samples = img.desc.samples;
        } else if (expected_w != w || expected_h != h || expected_samples != img.desc.samples) {
            throw std::logic_error("Attachment extent or sample count mismatch in pass '" + pass.name + "'");
        }
    };

    formats.color_count = static_cast<std::uint32_t>(pass.color_attachments.size());
    info.colors.reserve(pass.color_attachments.size());
    for (std::size_t i = 0; i < pass.color_attachments.size(); ++i) {
        const auto& decl = pass.color_attachments[i];
        const auto& v    = images[decl.handle.index];
        check_extent(v, decl.range);
        formats.color_formats[i] = v.desc.format;

        auto ops = decl.ops;
        if (v.origin == ResourceOrigin::Transient && v.export_target == nullptr && v.last_pass == exec_idx) {
            ops.store = rhi::StoreOp::DontCare;
        }

        std::shared_ptr<rhi::ImageView> view;
        if (!any_backbuffer) {
            const rhi::ImageViewDesc vdesc{
                .type       = rhi::ImageViewType::D2,
                .kind       = rhi::ImageViewUsage::ColorAttachment,
                .format     = v.desc.format,
                .aspect     = rhi::ImageAspect::Color,
                .range      = decl.range,
                .debug_name = v.name + ".color_att",
            };
            view = pool.get_or_create_view(v.physical_image, vdesc);
        }
        info.colors.push_back(rhi::RenderingAttachment<rhi::ColorAttachmentOps>{ std::move(view), ops });
    }

    if (pass.depth_attachment) {
        const auto& decl = *pass.depth_attachment;
        const auto& v    = images[decl.handle.index];
        check_extent(v, decl.range);
        formats.depth_format = v.desc.format;

        auto ops = decl.ops;
        const bool dead_transient =
            v.origin == ResourceOrigin::Transient && v.export_target == nullptr && v.last_pass == exec_idx;
        if (decl.read_only) {
            ops.load  = rhi::LoadOp::Load;
            ops.store = dead_transient ? rhi::StoreOp::DontCare : rhi::StoreOp::Store;
        } else if (dead_transient) {
            ops.store = rhi::StoreOp::DontCare;
        }

        std::shared_ptr<rhi::ImageView> view;
        if (!any_backbuffer) {
            const rhi::ImageViewDesc vdesc{
                .type       = rhi::ImageViewType::D2,
                .kind       = rhi::ImageViewUsage::DepthStencilAttachment,
                .format     = v.desc.format,
                .aspect     = rhi::has_stencil_format(v.desc.format) ? rhi::ImageAspect::DepthStencil : rhi::ImageAspect::Depth,
                .range      = decl.range,
                .debug_name = v.name + ".depth_att",
            };
            view = pool.get_or_create_view(v.physical_image, vdesc);
        }
        info.depth = rhi::RenderingAttachment<rhi::DepthAttachmentOps>{ std::move(view), ops };
    }

    info.width              = expected_w;
    info.height             = expected_h;
    formats.samples         = expected_samples;
    pass.rendering_info     = std::move(info);
    pass.attachment_formats = formats;
}

// Stage 5: Per-subresource barrier synthesis, RenderingInfo construction, StoreOp optimization & epilogue barriers.
void FrameGraph::Impl::synthesize_barriers_and_rendering() {
    std::unordered_map<const rhi::Image*, std::vector<PhysicalSubState>> phys_image_states;
    std::unordered_map<const rhi::Buffer*, PhysicalSubState>             phys_buffer_states;

    for (std::uint16_t i = 0; i < images.size(); ++i) {
        const auto& v = images[i];
        if (!v.physical_image) continue;
        auto& vec = phys_image_states[v.physical_image.get()];
        if (vec.empty()) vec.resize(v.subresource_count());
        if (v.origin == ResourceOrigin::Imported) {
            for (auto& s : vec) {
                s.usage            = v.initial_usage;
                s.owner_virtual_id = i;
            }
        }
    }
    for (std::uint16_t i = 0; i < buffers.size(); ++i) {
        const auto& v = buffers[i];
        if (!v.physical_buffer) continue;
        auto& st = phys_buffer_states[v.physical_buffer.get()];
        if (v.origin == ResourceOrigin::Imported) {
            st.usage            = v.initial_usage;
            st.owner_virtual_id = i;
        }
    }

    for (std::uint32_t exec_idx = 0; exec_idx < compiled_passes.size(); ++exec_idx) {
        auto& pass = passes[compiled_passes[exec_idx]];

        // 5a. Image barriers (per-subresource, coalesced)
        std::unordered_map<std::uint16_t, std::vector<std::optional<rhi::ResourceUsage>>> pass_img_reqs;
        std::vector<std::uint16_t> ordered_img_ids;
        for (const auto& acc : pass.image_accesses) {
            const auto& v = images[acc.handle.index];
            if (!v.physical_image) continue;
            auto& reqs = pass_img_reqs[acc.handle.index];
            if (reqs.empty()) {
                reqs.resize(v.subresource_count());
                ordered_img_ids.push_back(acc.handle.index);
            }

            for (std::uint32_t layer = acc.range.base_array_layer;
                 layer < acc.range.base_array_layer + acc.range.array_layer_count; ++layer) {
                for (std::uint32_t mip = acc.range.base_mip_level;
                     mip < acc.range.base_mip_level + acc.range.mip_level_count; ++mip) {
                    const auto s = v.subresource_index(mip, layer);
                    if (!reqs[s].has_value()) {
                        reqs[s] = acc.usage;
                    } else {
                        const auto merged = rhi::merge_compatible_read_usage(*reqs[s], acc.usage);
                        if (!merged) {
                            throw std::logic_error("Incompatible subresource accesses in pass '" + pass.name + "'");
                        }
                        reqs[s] = *merged;
                    }
                }
            }
        }

        for (const std::uint16_t img_idx : ordered_img_ids) {
            const auto& v    = images[img_idx];
            const auto& reqs = pass_img_reqs[img_idx];
            auto& phys_vec   = phys_image_states[v.physical_image.get()];

            std::vector<RawSubresourceTransition> raw;
            for (std::uint32_t layer = 0; layer < v.desc.array_layers; ++layer) {
                for (std::uint32_t mip = 0; mip < v.desc.mip_levels; ++mip) {
                    const auto s = v.subresource_index(mip, layer);
                    if (!reqs[s].has_value()) continue;

                    const auto req     = *reqs[s];
                    auto& phys         = phys_vec[s];
                    const bool new_own = (phys.owner_virtual_id != img_idx);
                    const bool discard = (v.origin == ResourceOrigin::Transient) && new_own;
                    const bool waw     = rhi::is_write_usage(phys.usage) && rhi::is_write_usage(req);

                    if (discard || phys.usage != req || waw) {
                        raw.push_back(RawSubresourceTransition{
                            .mip     = mip,
                            .layer   = layer,
                            .before  = phys.usage,
                            .after   = req,
                            .discard = discard,
                        });
                    }
                    phys.usage            = req;
                    phys.owner_virtual_id = img_idx;
                }
            }
            coalesce_image_barriers(v.physical_image.get(), raw, pass.pre_image_barriers);
        }

        // 5b. Buffer barriers
        for (const auto& acc : pass.buffer_accesses) {
            const auto& v = buffers[acc.handle.index];
            if (!v.physical_buffer) continue;
            auto& phys = phys_buffer_states[v.physical_buffer.get()];

            const bool first_ever_use = (phys.usage == rhi::ResourceUsage::Undefined &&
                                         phys.owner_virtual_id == kInvalidResourceIndex);
            const bool waw            = rhi::is_write_usage(phys.usage) && rhi::is_write_usage(acc.usage);
            if (!first_ever_use && (phys.usage != acc.usage || waw)) {
                pass.pre_buffer_barriers.push_back(rhi::BufferBarrier{
                    .buffer       = v.physical_buffer.get(),
                    .offset_bytes = 0,
                    .size_bytes   = 0,
                    .before       = phys.usage,
                    .after        = acc.usage,
                });
            }
            phys.usage            = acc.usage;
            phys.owner_virtual_id = acc.handle.index;
        }

        // 5c. Graphics RenderingInfo, AttachmentFormats & StoreOp optimization
        if (pass.type == PassType::Graphics) {
            build_graphics_rendering_info(pass, exec_idx);
        }
    }

    // 5d. Epilogue barriers for Imported & Exported resources with final_usage
    for (std::uint16_t i = 0; i < images.size(); ++i) {
        const auto& v = images[i];
        if (!v.live || !v.physical_image || v.final_usage == rhi::ResourceUsage::Undefined) continue;
        if (v.origin != ResourceOrigin::Imported && v.export_target == nullptr) continue;

        auto& phys_vec = phys_image_states[v.physical_image.get()];
        std::vector<RawSubresourceTransition> raw;
        for (std::uint32_t layer = 0; layer < v.desc.array_layers; ++layer) {
            for (std::uint32_t mip = 0; mip < v.desc.mip_levels; ++mip) {
                const auto s = v.subresource_index(mip, layer);
                auto& phys   = phys_vec[s];
                if (phys.owner_virtual_id == i && phys.usage != v.final_usage) {
                    raw.push_back(RawSubresourceTransition{
                        .mip     = mip,
                        .layer   = layer,
                        .before  = phys.usage,
                        .after   = v.final_usage,
                        .discard = false,
                    });
                    phys.usage = v.final_usage;
                }
            }
        }
        coalesce_image_barriers(v.physical_image.get(), raw, epilogue_image_barriers);
    }

    for (std::uint16_t i = 0; i < buffers.size(); ++i) {
        const auto& v = buffers[i];
        if (!v.live || !v.physical_buffer || v.final_usage == rhi::ResourceUsage::Undefined) continue;
        if (v.origin != ResourceOrigin::Imported) continue;

        auto& phys = phys_buffer_states[v.physical_buffer.get()];
        if (phys.owner_virtual_id == i && phys.usage != v.final_usage) {
            epilogue_buffer_barriers.push_back(rhi::BufferBarrier{
                .buffer       = v.physical_buffer.get(),
                .offset_bytes = 0,
                .size_bytes   = 0,
                .before       = phys.usage,
                .after        = v.final_usage,
            });
            phys.usage = v.final_usage;
        }
    }
}

void FrameGraph::compile() {
    if (impl_->compiled) throw std::logic_error("FrameGraph::compile() has already been called");

    const auto topo_order = impl_->topological_sort();
    impl_->cull_dead_passes(topo_order);
    impl_->analyze_lifetimes();
    impl_->allocate_transients();
    impl_->synthesize_barriers_and_rendering();

    impl_->compiled = true;
}

} // namespace vulchovy::render::fg
