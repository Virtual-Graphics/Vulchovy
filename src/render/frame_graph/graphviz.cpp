#include "render/frame_graph/frame_graph.h"
#include "frame_graph_internal.h"

#include <sstream>
#include <string>

namespace vulchovy::render::fg {
namespace {

const char* resource_usage_name(rhi::ResourceUsage usage) noexcept {
    switch (usage) {
    case rhi::ResourceUsage::Undefined:                           return "Undefined";
    case rhi::ResourceUsage::ColorAttachmentWrite:                return "ColorWrite";
    case rhi::ResourceUsage::ColorAttachmentReadWrite:            return "ColorReadWrite";
    case rhi::ResourceUsage::DepthStencilWrite:                   return "DepthWrite";
    case rhi::ResourceUsage::DepthStencilReadOnly:                return "DepthReadOnly";
    case rhi::ResourceUsage::VertexShaderRead:                    return "VertRead";
    case rhi::ResourceUsage::FragmentShaderRead:                  return "FragRead";
    case rhi::ResourceUsage::ComputeShaderRead:                   return "CompRead";
    case rhi::ResourceUsage::ShaderRead:                          return "ShaderRead";
    case rhi::ResourceUsage::ComputeShaderWrite:                  return "CompWrite";
    case rhi::ResourceUsage::ComputeShaderReadWrite:              return "CompReadWrite";
    case rhi::ResourceUsage::DepthStencilReadOnlyAndFragmentRead: return "DepthRO+FragRead";
    case rhi::ResourceUsage::VertexBuffer:                        return "VertexBuf";
    case rhi::ResourceUsage::IndexBuffer:                         return "IndexBuf";
    case rhi::ResourceUsage::UniformBuffer:                       return "UniformBuf";
    case rhi::ResourceUsage::IndirectBuffer:                      return "IndirectBuf";
    case rhi::ResourceUsage::TransferSrc:                         return "TransferSrc";
    case rhi::ResourceUsage::TransferDst:                         return "TransferDst";
    case rhi::ResourceUsage::Present:                             return "Present";
    }
    return "Unknown";
}

const char* pass_type_name(PassType type) noexcept {
    switch (type) {
    case PassType::Graphics: return "Graphics";
    case PassType::Compute:  return "Compute";
    case PassType::Transfer: return "Transfer";
    case PassType::Custom:   return "Custom";
    }
    return "Pass";
}

const char* origin_name(ResourceOrigin origin) noexcept {
    switch (origin) {
    case ResourceOrigin::Transient:  return "Transient";
    case ResourceOrigin::Imported:   return "Imported";
    case ResourceOrigin::Backbuffer: return "Backbuffer";
    }
    return "Resource";
}

std::string escape_dot(std::string_view text) {
    std::string out;
    out.reserve(text.size());
    for (const char ch : text) {
        if (ch == '"' || ch == '\\') out.push_back('\\');
        out.push_back(ch);
    }
    return out;
}

} // namespace

std::string FrameGraph::dump_graphviz() const {
    std::ostringstream oss;
    oss << "digraph FrameGraph {\n";
    oss << "  rankdir=LR;\n";
    oss << "  node [fontname=\"Helvetica\", fontsize=10];\n";
    oss << "  edge [fontname=\"Helvetica\", fontsize=9];\n\n";

    // Passes
    for (const auto& pass : impl_->passes) {
        oss << "  pass_" << pass.id << " [shape=box, style=\"rounded,filled";
        if (!pass.live) oss << ",dashed";
        oss << "\", fillcolor=\"" << (pass.live ? "#D9EDF7" : "#EEEEEE") << "\"";
        oss << ", color=\"" << (pass.live ? "#31708F" : "#999999") << "\"";
        oss << ", label=\"" << escape_dot(pass.name) << "\\n[" << pass_type_name(pass.type);
        if (pass.live && pass.exec_order != kInvalidPass) {
            oss << " #" << pass.exec_order;
        } else {
            oss << " CULLED";
        }
        if (pass.side_effect) oss << " SideEffect";
        oss << "]";
        if (!pass.pre_image_barriers.empty() || !pass.pre_buffer_barriers.empty()) {
            oss << "\\nbarriers: " << (pass.pre_image_barriers.size() + pass.pre_buffer_barriers.size());
        }
        oss << "\"];\n";
    }

    oss << "\n";

    // Images
    for (std::size_t i = 0; i < impl_->images.size(); ++i) {
        const auto& img = impl_->images[i];
        oss << "  img_" << i << " [shape=ellipse, style=\"filled";
        if (!img.live) oss << ",dashed";
        oss << "\", fillcolor=\"" << (img.origin == ResourceOrigin::Transient ? "#FCF8E3" : "#DFF0D8") << "\"";
        oss << ", label=\"" << escape_dot(img.name) << "\\n(" << origin_name(img.origin) << ") "
            << img.desc.extent.width << "x" << img.desc.extent.height;
        if (img.desc.mip_levels > 1) oss << " mips=" << img.desc.mip_levels;
        if (img.desc.array_layers > 1) oss << " layers=" << img.desc.array_layers;
        if (img.live && img.first_pass != kInvalidPass) {
            oss << "\\nlife=[" << img.first_pass << ".." << img.last_pass << "]";
        }
        if (img.aliased_in_frame) oss << " ALIASED";
        if (img.export_target) oss << " EXPORTED";
        oss << "\"];\n";
    }

    // Buffers
    for (std::size_t i = 0; i < impl_->buffers.size(); ++i) {
        const auto& buf = impl_->buffers[i];
        oss << "  buf_" << i << " [shape=note, style=\"filled";
        if (!buf.live) oss << ",dashed";
        oss << "\", fillcolor=\"#F2DEDE\"";
        oss << ", label=\"" << escape_dot(buf.name) << "\\n(" << origin_name(buf.origin) << ") "
            << buf.desc.size_bytes << "B";
        if (buf.live && buf.first_pass != kInvalidPass) {
            oss << "\\nlife=[" << buf.first_pass << ".." << buf.last_pass << "]";
        }
        oss << "\"];\n";
    }

    oss << "\n";

    // Access edges
    for (const auto& pass : impl_->passes) {
        const char* style = pass.live ? "" : ", style=dashed, color=\"#999999\"";
        for (const auto& acc : pass.image_accesses) {
            if (acc.is_write) {
                oss << "  pass_" << pass.id << " -> img_" << acc.handle.index
                    << " [label=\"" << resource_usage_name(acc.usage) << "\", color=\"#D9534F\"" << style << "];\n";
            } else {
                oss << "  img_" << acc.handle.index << " -> pass_" << pass.id
                    << " [label=\"" << resource_usage_name(acc.usage) << "\", color=\"#337AB7\"" << style << "];\n";
            }
        }
        for (const auto& acc : pass.buffer_accesses) {
            if (acc.is_write) {
                oss << "  pass_" << pass.id << " -> buf_" << acc.handle.index
                    << " [label=\"" << resource_usage_name(acc.usage) << "\", color=\"#D9534F\"" << style << "];\n";
            } else {
                oss << "  buf_" << acc.handle.index << " -> pass_" << pass.id
                    << " [label=\"" << resource_usage_name(acc.usage) << "\", color=\"#337AB7\"" << style << "];\n";
            }
        }
    }

    oss << "}\n";
    return oss.str();
}

} // namespace vulchovy::render::fg
