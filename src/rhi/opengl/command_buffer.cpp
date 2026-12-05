#include "rhi/opengl/command_buffer.h"

#include "rhi/device.h"
#include "rhi/opengl/frame_buffer.h"
#include "rhi/opengl/image_view.h"
#include "rhi/opengl/sampler.h"

#include <algorithm>
#include <array>
#include <stdexcept>

namespace vulchovy::rhi::gl {
namespace {

void validate_size(const rhi::Device& device, std::uint32_t width, std::uint32_t height) {
    if (width == 0 || height == 0 || width > device.limits().max_render_target_width ||
        height > device.limits().max_render_target_height) {
        throw std::invalid_argument("Rendering extent exceeds device limits");
    }
}

void validate_attachment(const rhi::Device& device, const RenderingInfo& info,
                         const rhi::ImageView* view, ImageViewUsage kind) {
    if (!view || &view->device() != &device || view->desc().kind != kind) {
        throw std::invalid_argument("Rendering attachment must have the required kind and device");
    }
    require_opengl_image_view(*view);
    const auto& desc = view->desc();
    const auto& image = view->image().desc();
    const auto mip = desc.range.base_mip_level;
    if (desc.type != ImageViewType::D2 || desc.range.mip_level_count != 1 ||
        desc.range.array_layer_count != 1 || desc.aspect == ImageAspect::Stencil ||
        info.width != std::max(1u, image.extent.width >> mip) ||
        info.height != std::max(1u, image.extent.height >> mip)) {
        throw std::invalid_argument("Rendering attachment must be a full-extent single-layer 2D view");
    }
}

void discard_attachments(bool default_framebuffer, bool color, bool depth) {
    std::array<GLenum, 2> attachments{};
    GLsizei count = 0;
    if (color) attachments[count++] = default_framebuffer ? GL_COLOR : GL_COLOR_ATTACHMENT0;
    if (depth) attachments[count++] = default_framebuffer ? GL_DEPTH : GL_DEPTH_ATTACHMENT;
    if (count != 0) glInvalidateFramebuffer(GL_DRAW_FRAMEBUFFER, count, attachments.data());
}

void load_attachments(const RenderingInfo& info, bool default_framebuffer) {
    discard_attachments(default_framebuffer, info.color && info.color->ops.load == LoadOp::DontCare,
                        info.depth && info.depth->ops.load == LoadOp::DontCare);
    const bool clear_color = info.color && info.color->ops.load == LoadOp::Clear;
    const bool clear_depth = info.depth && info.depth->ops.load == LoadOp::Clear;
    if (!clear_color && !clear_depth) return;

    const GLboolean scissor = glIsEnabledi(GL_SCISSOR_TEST, 0);
    if (scissor) glDisablei(GL_SCISSOR_TEST, 0);
    if (clear_color) {
        std::array<GLboolean, 4> mask{};
        glGetBooleani_v(GL_COLOR_WRITEMASK, 0, mask.data());
        glColorMaski(0, GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
        glClearBufferfv(GL_COLOR, 0, glm::value_ptr(info.color->ops.clear));
        glColorMaski(0, mask[0], mask[1], mask[2], mask[3]);
    }
    if (clear_depth) {
        GLboolean mask = GL_FALSE;
        glGetBooleanv(GL_DEPTH_WRITEMASK, &mask);
        glDepthMask(GL_TRUE);
        glClearBufferfv(GL_DEPTH, 0, &info.depth->ops.clear);
        glDepthMask(mask);
    }
    if (scissor) glEnablei(GL_SCISSOR_TEST, 0);
}

} // namespace

void CommandBuffer::begin() {
    if (state_ != State::Initial) throw std::logic_error("Command buffer has already begun");
    state_ = State::Recording;
}

void CommandBuffer::begin_rendering(RenderingInfo info) {
    if (!info.color && !info.depth) throw std::invalid_argument("Rendering requires an attachment");
    if (info.color) validate_attachment(device_, info, info.color->view.get(), ImageViewUsage::ColorAttachment);
    if (info.depth) validate_attachment(device_, info, info.depth->view.get(), ImageViewUsage::DepthStencilAttachment);
    if (info.color && info.depth && info.color->view->image().desc().samples != info.depth->view->image().desc().samples) {
        throw std::invalid_argument("Rendering attachments must have matching sample counts");
    }
    record_rendering(std::move(info), false);
}

void CommandBuffer::begin_default_rendering(std::uint32_t width, std::uint32_t height,
                                            ColorAttachmentOps color, DepthAttachmentOps depth, const char* name) {
    record_rendering({ .width = width,
                       .height = height,
                       .color = RenderingAttachment<ColorAttachmentOps>{ {}, color },
                       .depth = RenderingAttachment<DepthAttachmentOps>{ {}, depth },
                       .debug_name = name }, true);
}

void CommandBuffer::record_rendering(RenderingInfo info, bool default_framebuffer) {
    if (state_ != State::Recording || rendering_) throw std::logic_error("Cannot begin rendering at this point");
    validate_size(device_, info.width, info.height);
    const RenderingEnd end{ default_framebuffer, info.color && info.color->ops.store == StoreOp::DontCare,
                            info.depth && info.depth->ops.store == StoreOp::DontCare };
    commands_.emplace_back([info = std::move(info), default_framebuffer](ReplayState& state) {
        if (!info.debug_name.empty()) state.debug_scope.emplace(info.debug_name.c_str());
        if (default_framebuffer) {
            FrameBuffer::unbind();
        } else {
            state.framebuffer.set_rendering_attachments(info.color ? info.color->view.get() : nullptr,
                                                        info.depth ? info.depth->view.get() : nullptr);
            if (!state.framebuffer.complete()) throw std::runtime_error("Rendering framebuffer is incomplete");
            state.framebuffer.bind();
        }
        glViewport(0, 0, static_cast<GLsizei>(info.width), static_cast<GLsizei>(info.height));
        load_attachments(info, default_framebuffer);
    });
    rendering_ = end;
}

void CommandBuffer::end_rendering() {
    require_rendering();
    commands_.emplace_back([end = *rendering_](ReplayState& state) {
        discard_attachments(end.default_framebuffer, end.discard_color, end.discard_depth);
        if (!end.default_framebuffer) {
            FrameBuffer::unbind();
            state.framebuffer.set_rendering_attachments(nullptr, nullptr);
        }
        state.debug_scope.reset();
    });
    rendering_.reset();
}

void CommandBuffer::end() {
    if (state_ != State::Recording || rendering_) throw std::logic_error("Cannot finish recording at this point");
    state_ = State::Executable;
}

void CommandBuffer::require_rendering() const {
    if (!rendering_) throw std::logic_error("Command requires an active rendering scope");
}

void CommandBuffer::bind_pipeline(const PipelineState& pipeline, const Program& program) {
    require_rendering();
    commands_.emplace_back([pipeline, &program](ReplayState&) {
        pipeline.apply();
        program.use();
    });
}

void CommandBuffer::bind_sampled_image(std::uint32_t unit, const rhi::ImageView& view, const rhi::Sampler& sampler) {
    require_rendering();
    if (&view.device() != &device_ || &sampler.device() != &device_ || view.desc().kind != ImageViewUsage::Sampled) {
        throw std::invalid_argument("Sampled image and sampler must belong to the command buffer's device");
    }
    const auto& image_view = require_opengl_image_view(view);
    const auto& native_sampler = require_opengl_sampler(sampler);
    commands_.emplace_back([unit, &image_view, &native_sampler](ReplayState&) {
        glBindTextureUnit(unit, image_view.native_texture());
        glBindSampler(unit, native_sampler.native_sampler());
    });
}

void CommandBuffer::draw_indexed(const VertexArray& vao) {
    require_rendering();
    commands_.emplace_back([&vao](ReplayState&) {
        vao.bind();
        glDrawElements(GL_TRIANGLES, static_cast<GLsizei>(vao.index_count()),
                       static_cast<GLenum>(vao.index_type()), nullptr);
    });
}

void CommandBuffer::replay(FrameBuffer& framebuffer) {
    if (state_ != State::Executable) throw std::logic_error("Only a finished command buffer may be submitted once");
    state_ = State::Submitted;
    ReplayState state{ framebuffer };
    PipelineState::reset_cache();
    try {
        for (const auto& command : commands_) command(state);
    } catch (...) {
        FrameBuffer::unbind();
        framebuffer.set_rendering_attachments(nullptr, nullptr);
        Program::unuse();
        VertexArray::unbind();
        commands_.clear();
        throw;
    }
    Program::unuse();
    VertexArray::unbind();
    commands_.clear();
}

CommandBuffer& require_opengl_command_buffer(rhi::CommandBuffer& commands) {
    auto* native = dynamic_cast<CommandBuffer*>(&commands);
    if (!native) throw std::invalid_argument("Command buffer does not use OpenGL");
    return *native;
}

} // namespace vulchovy::rhi::gl
