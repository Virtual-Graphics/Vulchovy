#pragma once

#include "rhi/command_buffer.h"
#include "rhi/opengl/debug.h"
#include "rhi/opengl/pipeline_state.h"
#include "rhi/opengl/program.h"
#include "rhi/opengl/uniform_buffer.h"
#include "rhi/opengl/vertex_array.h"
#include "rhi/sampler.h"

#include <functional>
#include <utility>
#include <vector>

namespace vulchovy::rhi::gl {

class FrameBuffer;

// GL objects borrowed by draw commands must live through submit on the current context.
class CommandBuffer final : public rhi::CommandBuffer {
public:
    explicit CommandBuffer(const rhi::Device& device) : device_(device) {}
    const rhi::Device& device() const noexcept { return device_; }

    void begin() override;
    void begin_rendering(RenderingInfo info) override;
    void end_rendering() override;
    void end() override;
    void begin_default_rendering(std::uint32_t width, std::uint32_t height, ColorAttachmentOps color, DepthAttachmentOps depth, const char* name);

    void bind_pipeline(const PipelineState& pipeline, const Program& program);
    void bind_sampled_image(std::uint32_t unit, const rhi::ImageView& view, const rhi::Sampler& sampler);
    void draw_indexed(const VertexArray& vao);

    template<class T>
    void set_uniform(Program& program, std::string name, T value) {
        require_rendering();
        commands_.emplace_back([&program, name = std::move(name), value](ReplayState&) {
            program.set(name.c_str(), value);
        });
    }

    template<class T>
    void update_uniform_buffer(UniformBuffer& buffer, std::uint32_t binding, T value) {
        require_rendering();
        commands_.emplace_back([&buffer, binding, value](ReplayState&) {
            buffer.set_sub_data(value);
            buffer.bind_base(binding);
        });
    }

    void replay(FrameBuffer& framebuffer);

private:
    enum class State { Initial, Recording, Executable, Submitted };

    struct ReplayState {
        FrameBuffer& framebuffer;
        std::optional<DebugScope> debug_scope;
    };

    struct RenderingEnd {
        bool default_framebuffer;
        bool discard_color;
        bool discard_depth;
    };

    void require_rendering() const;
    void record_rendering(RenderingInfo info, bool default_framebuffer);

    const rhi::Device& device_;
    State state_ = State::Initial;
    std::optional<RenderingEnd> rendering_;
    std::vector<std::function<void(ReplayState&)>> commands_;
};

CommandBuffer& require_opengl_command_buffer(rhi::CommandBuffer& commands);

} // namespace vulchovy::rhi::gl
