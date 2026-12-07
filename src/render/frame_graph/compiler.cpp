#include "compiler.h"
#include "rhi/log.h"

#include <algorithm>
#include <functional>
#include <queue>
#include <stdexcept>
#include <unordered_map>
#include <utility>

namespace vulchovy::render::fg {
namespace {

bool ranges_overlap(const rhi::ImageSubresourceRange& a, const rhi::ImageSubresourceRange& b) noexcept {
    return a.base_mip_level < (b.base_mip_level + b.mip_level_count) &&
           b.base_mip_level < (a.base_mip_level + a.mip_level_count) &&
           a.base_array_layer < (b.base_array_layer + b.array_layer_count) &&
           b.base_array_layer < (a.base_array_layer + a.array_layer_count);
}

void add_dep(detail::PassNode& pass, std::uint32_t pred) {
    if (pred == pass.id) return;
    if (std::find(pass.dependencies.begin(), pass.dependencies.end(), pred) == pass.dependencies.end()) {
        pass.dependencies.push_back(pred);
    }
}

struct ImageRangeState {
    rhi::ImageSubresourceRange range{};
    rhi::ResourceUsage         usage = rhi::ResourceUsage::Undefined;
    std::uint16_t              owner = kInvalidResourceIndex;
};

struct BufferState {
    rhi::ResourceUsage usage = rhi::ResourceUsage::Undefined;
    std::uint16_t      owner = kInvalidResourceIndex;
};

} // namespace

void Compiler::compile() {
    build_dependencies();
    const auto topo_order = topological_sort();
    cull_dead_passes(topo_order);
    allocate_transients();
    synthesize_barriers_and_rendering();

    if (rhi::log::enabled(rhi::LogLevel::Trace)) {
        std::size_t barriers = graph_.epilogue_image_barriers_.size() + graph_.epilogue_buffer_barriers_.size();
        for (const std::uint32_t id : graph_.compiled_passes_) {
            barriers += graph_.passes_[id].pre_image_barriers.size() + graph_.passes_[id].pre_buffer_barriers.size();
        }
        rhi::log::trace("[Frame Graph][Compiler]\tCompiled {}/{} live passes | {} images | {} buffers | {} barriers",
                        graph_.compiled_passes_.size(), graph_.passes_.size(),
                        graph_.images_.size(), graph_.buffers_.size(), barriers);
    }
}

// Build RAW / WAR / WAW edges purely via overlapping range checks across passes.
void Compiler::build_dependencies() {
    for (std::uint32_t i = 0; i < graph_.passes_.size(); ++i) {
        auto& curr = graph_.passes_[i];
        for (std::uint32_t j = 0; j < i; ++j) {
            const auto& prev = graph_.passes_[j];

            for (const auto& a : curr.image_accesses) {
                for (const auto& b : prev.image_accesses) {
                    if (a.handle == b.handle && (a.is_write || b.is_write) && ranges_overlap(a.range, b.range)) {
                        add_dep(curr, j);
                    }
                }
            }
            for (const auto& a : curr.buffer_accesses) {
                for (const auto& b : prev.buffer_accesses) {
                    if (a.handle == b.handle && (a.is_write || b.is_write)) {
                        add_dep(curr, j);
                    }
                }
            }
        }
    }
}

// Stable Kahn topological sort (min-heap preserves declaration order for independent passes).
std::vector<std::uint32_t> Compiler::topological_sort() const {
    const std::size_t n = graph_.passes_.size();
    std::vector<std::uint32_t> in_degree(n, 0);
    std::vector<std::vector<std::uint32_t>> dependents(n);
    for (const auto& pass : graph_.passes_) {
        in_degree[pass.id] = static_cast<std::uint32_t>(pass.dependencies.size());
        for (const std::uint32_t pred : pass.dependencies) dependents[pred].push_back(pass.id);
    }

    std::priority_queue<std::uint32_t, std::vector<std::uint32_t>, std::greater<std::uint32_t>> ready;
    for (std::uint32_t i = 0; i < n; ++i) {
        if (in_degree[i] == 0) ready.push(i);
    }

    std::vector<std::uint32_t> order;
    order.reserve(n);
    while (!ready.empty()) {
        const std::uint32_t curr = ready.top();
        ready.pop();
        order.push_back(curr);
        for (const std::uint32_t next : dependents[curr]) {
            if (--in_degree[next] == 0) ready.push(next);
        }
    }
    if (order.size() != n) {
        rhi::log::error("[Frame Graph][Compiler]\tCycle detected in pass dependencies ({} passes)", n);
        throw std::logic_error("Cycle detected in FrameGraph pass dependencies");
    }
    return order;
}

// Backward reachability from side-effect & external-writing passes.
void Compiler::cull_dead_passes(const std::vector<std::uint32_t>& topo_order) {
    std::queue<std::uint32_t> q;
    auto mark_live = [&](std::uint32_t id) {
        if (!graph_.passes_[id].live) {
            graph_.passes_[id].live = true;
            q.push(id);
        }
    };

    for (const auto& pass : graph_.passes_) {
        if (pass.side_effect) {
            mark_live(pass.id);
            continue;
        }
        const bool writes_external =
            std::any_of(pass.image_accesses.begin(), pass.image_accesses.end(), [&](const auto& a) {
                return a.is_write && graph_.images_[a.handle.index].origin != detail::ResourceOrigin::Transient;
            }) ||
            std::any_of(pass.buffer_accesses.begin(), pass.buffer_accesses.end(), [&](const auto& a) {
                return a.is_write && graph_.buffers_[a.handle.index].origin != detail::ResourceOrigin::Transient;
            });
        if (writes_external) mark_live(pass.id);
    }

    while (!q.empty()) {
        const std::uint32_t curr = q.front();
        q.pop();
        for (const std::uint32_t pred : graph_.passes_[curr].dependencies) mark_live(pred);
    }

    graph_.compiled_passes_.clear();
    for (const std::uint32_t id : topo_order) {
        if (graph_.passes_[id].live) {
            graph_.passes_[id].exec_order = static_cast<std::uint32_t>(graph_.compiled_passes_.size());
            graph_.compiled_passes_.push_back(id);
        } else {
            rhi::log::trace("[Frame Graph][Compiler]\tCulled dead pass '{}'", graph_.passes_[id].name);
        }
    }
}

// Compute lifetimes, infer usage flags from live passes, and allocate/recycle transients in pass order.
void Compiler::allocate_transients() {
    for (std::uint32_t exec_idx = 0; exec_idx < graph_.compiled_passes_.size(); ++exec_idx) {
        const auto& pass = graph_.passes_[graph_.compiled_passes_[exec_idx]];
        for (const auto& acc : pass.image_accesses) {
            auto& v = graph_.images_[acc.handle.index];
            v.live  = true;
            if (v.first_pass == detail::kInvalidPass) v.first_pass = exec_idx;
            v.last_pass      = exec_idx;
            v.inferred_usage = v.inferred_usage | rhi::usage_to_image_usage(acc.usage);
        }
        for (const auto& acc : pass.buffer_accesses) {
            auto& v = graph_.buffers_[acc.handle.index];
            v.live  = true;
            if (v.first_pass == detail::kInvalidPass) v.first_pass = exec_idx;
            v.last_pass      = exec_idx;
            v.inferred_usage = v.inferred_usage | rhi::usage_to_buffer_usage(acc.usage);
        }
    }

    for (std::uint32_t exec_idx = 0; exec_idx < graph_.compiled_passes_.size(); ++exec_idx) {
        for (auto& v : graph_.images_) {
            if (v.origin == detail::ResourceOrigin::Transient && v.live && v.first_pass == exec_idx) {
                v.physical = graph_.pool_.acquire_image(rhi::ImageDesc{
                    .dimension       = v.desc.dimension,
                    .format          = v.desc.format,
                    .extent          = v.desc.extent,
                    .mip_levels      = v.desc.mip_levels,
                    .array_layers    = v.desc.array_layers,
                    .samples         = v.desc.samples,
                    .usage           = v.inferred_usage | v.desc.extra_usage,
                    .cube_compatible = v.desc.cube_compatible,
                    .debug_name      = v.name,
                });
            }
        }
        for (auto& v : graph_.buffers_) {
            if (v.origin == detail::ResourceOrigin::Transient && v.live && v.first_pass == exec_idx) {
                v.physical = graph_.pool_.acquire_buffer(rhi::BufferDesc{
                    .size_bytes = v.desc.size_bytes,
                    .usage      = v.inferred_usage | v.desc.extra_usage,
                    .memory     = v.desc.memory,
                });
            }
        }
        // Release at last_pass so non-overlapping lifetimes can reuse the same physical object intra-frame.
        for (auto& v : graph_.images_) {
            if (v.origin == detail::ResourceOrigin::Transient && v.live && v.last_pass == exec_idx) {
                graph_.pool_.release_image(v.physical);
            }
        }
        for (auto& v : graph_.buffers_) {
            if (v.origin == detail::ResourceOrigin::Transient && v.live && v.last_pass == exec_idx) {
                graph_.pool_.release_buffer(v.physical);
            }
        }
    }
}

void Compiler::build_rendering_info(detail::PassNode& pass, std::uint32_t exec_idx) {
    if (pass.color_attachments.empty() && !pass.depth_attachment) {
        throw std::logic_error("Graphics pass '" + pass.name + "' must declare at least one attachment");
    }

    std::sort(pass.color_attachments.begin(), pass.color_attachments.end(),
              [](const auto& a, const auto& b) { return a.slot < b.slot; });
    for (std::size_t i = 0; i < pass.color_attachments.size(); ++i) {
        if (pass.color_attachments[i].slot != i) {
            throw std::logic_error("Color attachment slots must be contiguous starting at 0 in pass '" + pass.name + "'");
        }
    }

    bool any_bb        = false;
    bool any_offscreen = false;
    auto check_origin  = [&](ImageHandle h) {
        if (graph_.images_[h.index].origin == detail::ResourceOrigin::Backbuffer) any_bb = true;
        else any_offscreen = true;
    };
    for (const auto& c : pass.color_attachments) check_origin(c.handle);
    if (pass.depth_attachment) check_origin(pass.depth_attachment->handle);
    if (any_bb && any_offscreen) {
        throw std::logic_error("Pass '" + pass.name + "' cannot mix backbuffer and offscreen attachments");
    }

    rhi::RenderingInfo info{ .window_output = any_bb, .debug_name = pass.name };
    rhi::AttachmentFormats formats{ .color_count = static_cast<std::uint32_t>(pass.color_attachments.size()) };

    auto set_extent = [&](const detail::VirtualImage& v, const rhi::ImageSubresourceRange& r) {
        const auto w = std::max(1u, v.desc.extent.width >> r.base_mip_level);
        const auto h = std::max(1u, v.desc.extent.height >> r.base_mip_level);
        if (info.width == 0) {
            info.width      = w;
            info.height     = h;
            formats.samples = v.desc.samples;
        } else if (info.width != w || info.height != h || formats.samples != v.desc.samples) {
            throw std::logic_error("Attachment extent or sample count mismatch in pass '" + pass.name + "'");
        }
    };

    for (std::size_t i = 0; i < pass.color_attachments.size(); ++i) {
        const auto& decl = pass.color_attachments[i];
        const auto& v    = graph_.images_[decl.handle.index];
        set_extent(v, decl.range);
        formats.color_formats[i] = v.desc.format;

        auto ops = decl.ops;
        if (v.origin == detail::ResourceOrigin::Transient && v.last_pass == exec_idx) {
            ops.store = rhi::StoreOp::DontCare;
        }

        std::shared_ptr<rhi::ImageView> view;
        if (!any_bb) {
            view = graph_.pool_.get_or_create_view(v.physical, {
                .type       = rhi::ImageViewType::D2,
                .kind       = rhi::ImageViewUsage::ColorAttachment,
                .format     = v.desc.format,
                .aspect     = rhi::ImageAspect::Color,
                .range      = decl.range,
                .debug_name = v.name + ".color_att",
            });
        }
        info.colors.push_back({ std::move(view), ops });
    }

    if (pass.depth_attachment) {
        const auto& decl = *pass.depth_attachment;
        const auto& v    = graph_.images_[decl.handle.index];
        set_extent(v, decl.range);
        formats.depth_format = v.desc.format;

        auto ops = decl.ops;
        const bool dead = (v.origin == detail::ResourceOrigin::Transient && v.last_pass == exec_idx);
        if (decl.read_only) {
            ops.load  = rhi::LoadOp::Load;
            ops.store = dead ? rhi::StoreOp::DontCare : rhi::StoreOp::Store;
        } else if (dead) {
            ops.store = rhi::StoreOp::DontCare;
        }

        std::shared_ptr<rhi::ImageView> view;
        if (!any_bb) {
            const auto aspect = rhi::has_stencil_format(v.desc.format)
                                    ? rhi::ImageAspect::DepthStencil
                                    : rhi::ImageAspect::Depth;
            view = graph_.pool_.get_or_create_view(v.physical, {
                .type       = rhi::ImageViewType::D2,
                .kind       = rhi::ImageViewUsage::DepthStencilAttachment,
                .format     = v.desc.format,
                .aspect     = aspect,
                .range      = decl.range,
                .debug_name = v.name + ".depth_att",
            });
        }
        info.depth = rhi::RenderingAttachment<rhi::DepthAttachmentOps>{ std::move(view), ops };
    }

    pass.rendering_info     = std::move(info);
    pass.attachment_formats = formats;
}

// Lightweight range-based barrier synthesis & RenderingInfo generation.
void Compiler::synthesize_barriers_and_rendering() {
    std::unordered_map<const rhi::Image*, std::vector<ImageRangeState>> img_states;
    std::unordered_map<const rhi::Buffer*, BufferState>                 buf_states;

    for (std::uint16_t i = 0; i < graph_.images_.size(); ++i) {
        const auto& v = graph_.images_[i];
        if (v.origin == detail::ResourceOrigin::Imported && v.physical) {
            img_states[v.physical.get()].push_back({
                .range = graph_.normalize_range(v, kAllSubresources),
                .usage = v.initial_usage,
                .owner = i,
            });
        }
    }
    for (std::uint16_t i = 0; i < graph_.buffers_.size(); ++i) {
        const auto& v = graph_.buffers_[i];
        if (v.origin == detail::ResourceOrigin::Imported && v.physical) {
            buf_states[v.physical.get()] = { v.initial_usage, i };
        }
    }

    for (std::uint32_t exec_idx = 0; exec_idx < graph_.compiled_passes_.size(); ++exec_idx) {
        auto& pass = graph_.passes_[graph_.compiled_passes_[exec_idx]];

        for (const auto& acc : pass.image_accesses) {
            const auto& v = graph_.images_[acc.handle.index];
            if (!v.physical) continue;

            auto& states         = img_states[v.physical.get()];
            auto  prev_usage     = rhi::ResourceUsage::Undefined;
            bool  all_same_prev  = true;
            bool  any_overlap    = false;
            bool  same_owner_all = true;

            for (const auto& s : states) {
                if (!ranges_overlap(s.range, acc.range)) continue;
                if (!any_overlap) {
                    prev_usage  = s.usage;
                    any_overlap = true;
                } else if (s.usage != prev_usage) {
                    all_same_prev = false;
                }
                if (s.owner != acc.handle.index) same_owner_all = false;
            }

            const bool discard = (v.origin == detail::ResourceOrigin::Transient) && (!any_overlap || !same_owner_all);
            const bool waw     = rhi::is_write_usage(prev_usage) && rhi::is_write_usage(acc.usage);

            if (!any_overlap || all_same_prev) {
                if (discard || prev_usage != acc.usage || waw) {
                    pass.pre_image_barriers.push_back({ v.physical.get(), acc.range, prev_usage, acc.usage, discard });
                }
            } else {
                for (const auto& s : states) {
                    if (!ranges_overlap(s.range, acc.range)) continue;
                    const bool d = (v.origin == detail::ResourceOrigin::Transient) && (s.owner != acc.handle.index);
                    if (d || s.usage != acc.usage || (rhi::is_write_usage(s.usage) && rhi::is_write_usage(acc.usage))) {
                        pass.pre_image_barriers.push_back({ v.physical.get(), s.range, s.usage, acc.usage, d });
                    }
                }
            }

            std::erase_if(states, [&](const ImageRangeState& s) { return ranges_overlap(s.range, acc.range); });
            states.push_back({ acc.range, acc.usage, acc.handle.index });
        }

        for (const auto& acc : pass.buffer_accesses) {
            const auto& v = graph_.buffers_[acc.handle.index];
            if (!v.physical) continue;
            auto& st = buf_states[v.physical.get()];
            const bool first = (st.usage == rhi::ResourceUsage::Undefined && st.owner == kInvalidResourceIndex);
            const bool waw   = rhi::is_write_usage(st.usage) && rhi::is_write_usage(acc.usage);
            if (!first && (st.usage != acc.usage || waw)) {
                pass.pre_buffer_barriers.push_back({ v.physical.get(), 0, 0, st.usage, acc.usage });
            }
            st = { acc.usage, acc.handle.index };
        }

        if (pass.is_graphics) build_rendering_info(pass, exec_idx);
    }

    // Epilogue barriers for Imported resources with explicit final_usage.
    for (std::uint16_t i = 0; i < graph_.images_.size(); ++i) {
        const auto& v = graph_.images_[i];
        if (!v.live || v.origin != detail::ResourceOrigin::Imported || !v.physical ||
            v.final_usage == rhi::ResourceUsage::Undefined) continue;
        for (const auto& s : img_states[v.physical.get()]) {
            if (s.owner == i && s.usage != v.final_usage) {
                graph_.epilogue_image_barriers_.push_back({ v.physical.get(), s.range, s.usage, v.final_usage, false });
            }
        }
    }
    for (std::uint16_t i = 0; i < graph_.buffers_.size(); ++i) {
        const auto& v = graph_.buffers_[i];
        if (!v.live || v.origin != detail::ResourceOrigin::Imported || !v.physical ||
            v.final_usage == rhi::ResourceUsage::Undefined) continue;
        const auto& st = buf_states[v.physical.get()];
        if (st.owner == i && st.usage != v.final_usage) {
            graph_.epilogue_buffer_barriers_.push_back({ v.physical.get(), 0, 0, st.usage, v.final_usage });
        }
    }
}

} // namespace vulchovy::render::fg
