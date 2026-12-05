#pragma once

#include "rhi/rendering_info.h"

namespace vulchovy::rhi {

// One-shot recording. Begin/end rendering pairs can be recorded in a single buffer.
class CommandBuffer {
public:
    virtual ~CommandBuffer() = default;
    CommandBuffer(const CommandBuffer&) = delete;
    CommandBuffer& operator=(const CommandBuffer&) = delete;

    virtual void begin() = 0;
    virtual void begin_rendering(RenderingInfo info) = 0;
    virtual void end_rendering() = 0;
    virtual void end() = 0;

protected:
    CommandBuffer() = default;
};

} // namespace vulchovy::rhi
