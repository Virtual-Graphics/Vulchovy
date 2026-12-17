#pragma once

#include "render/render_context.h"

#include <cstddef>
#include <memory>
#include <span>
#include <vector>

namespace vulchovy::rhi {
class Buffer;
class Device;
} // namespace vulchovy::rhi

namespace vulchovy::render {

// 基于 host-visible uniform 块的线性分配器。分配时数据立即通过映射写入；
// reset() 会回收所有块，因此只能在 GPU 读完这些块之后调用。
// 块不会被重新分配，保证已录制的 buffer 引用始终有效。
class UniformArena {
public:
    static constexpr std::size_t kChunkSize = 256 * 1024;

    explicit UniformArena(rhi::Device& device);
    UniformArena(UniformArena&&) noexcept;
    ~UniformArena();

    UniformAllocation allocate(std::span<const std::byte> bytes);
    void reset() noexcept;
    std::size_t chunk_count() const noexcept { return chunks_.size(); }

private:
    rhi::Device* device_;
    std::size_t  alignment_;
    std::vector<std::shared_ptr<rhi::Buffer>> chunks_;
    std::size_t  current_ = 0;  // 正在填充的块；没有打开的块时等于 chunks_.size()
    std::size_t  offset_  = 0;
};

} // namespace vulchovy::render
