#pragma once

#include "render/frame_graph/frame_graph.h"

#include <cstdint>
#include <vector>

namespace vulchovy::render::fg {

// Compiles a recorded FrameGraph: dependency edges, topological sort, dead-pass culling,
// transient allocation, barrier synthesis, and Graphics RenderingInfo construction.
class Compiler {
public:
    explicit Compiler(FrameGraph& graph) noexcept : graph_(graph) {}
    void compile();

private:
    void                       build_dependencies();
    std::vector<std::uint32_t> topological_sort() const;
    void                       cull_dead_passes(const std::vector<std::uint32_t>& topo_order);
    void                       allocate_transients();
    void                       synthesize_barriers_and_rendering();
    void                       build_rendering_info(detail::PassNode& pass, std::uint32_t exec_idx);

    FrameGraph& graph_;
};

} // namespace vulchovy::render::fg
