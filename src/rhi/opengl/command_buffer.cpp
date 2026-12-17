#include "rhi/opengl/command_buffer.h"

#include "rhi/device.h"
#include "rhi/opengl/debug.h"
#include "rhi/opengl/device_buffer.h"
#include "rhi/opengl/frame_buffer.h"
#include "rhi/opengl/image.h"
#include "rhi/opengl/image_view.h"
#include "rhi/opengl/pipeline.h"
#include "rhi/opengl/sampler.h"
#include "rhi/opengl/vertex_array.h"

#include <algorithm>
#include <array>
#include <limits>
#include <stdexcept>
#include <variant>

namespace vulchovy::rhi::gl {

struct CommandBuffer::ReplayState {
    FrameBuffer& framebuffer;
    std::optional<DebugScope> debug_scope;
    std::optional<VertexArray> vertex_array;
    std::vector<std::uint32_t> enabled_attributes;
};

namespace {

struct VertexAttributeFormat {
    GLint     components;
    GLenum    type;
    GLboolean normalized;
    GLuint    size_bytes;
};

VertexAttributeFormat vertex_attribute_format(VertexFormat format) {
    switch (format) {
    case VertexFormat::Float32x2: return { 2, GL_FLOAT, GL_FALSE, 2 * sizeof(float) };
    case VertexFormat::Float32x3: return { 3, GL_FLOAT, GL_FALSE, 3 * sizeof(float) };
    case VertexFormat::Float32x4: return { 4, GL_FLOAT, GL_FALSE, 4 * sizeof(float) };
    case VertexFormat::UNorm8x4:  return { 4, GL_UNSIGNED_BYTE, GL_TRUE, 4 * sizeof(std::uint8_t) };
    }
    throw std::invalid_argument("Unsupported vertex format");
}

GLenum gl_topology(PrimitiveTopology topology) {
    switch (topology) {
    case PrimitiveTopology::Triangles:     return GL_TRIANGLES;
    case PrimitiveTopology::TriangleStrip: return GL_TRIANGLE_STRIP;
    case PrimitiveTopology::Lines:         return GL_LINES;
    case PrimitiveTopology::Points:        return GL_POINTS;
    }
    throw std::invalid_argument("Unsupported primitive topology");
}

std::size_t index_element_size(IndexType type) {
    switch (type) {
    case IndexType::Uint16: return sizeof(std::uint16_t);
    case IndexType::Uint32: return sizeof(std::uint32_t);
    }
    throw std::invalid_argument("Unsupported index type");
}

void validate_vertex_layout(const rhi::VertexLayout& layout, const DeviceLimits& limits) {
    std::vector<std::uint32_t> strides(limits.max_vertex_bindings);
    for (const auto& binding : layout.bindings) {
        if (binding.slot >= strides.size() || binding.stride_bytes == 0 ||
            binding.stride_bytes > limits.max_vertex_stride || strides[binding.slot] != 0) {
            throw std::invalid_argument("Invalid or duplicate vertex binding");
        }
        strides[binding.slot] = binding.stride_bytes;
    }

    std::vector<bool> locations(limits.max_vertex_attributes);
    for (const auto& attribute : layout.attributes) {
        const auto size_bytes = vertex_attribute_format(attribute.format).size_bytes;
        if (attribute.location >= locations.size() || locations[attribute.location] ||
            attribute.slot >= strides.size() || attribute.offset_bytes > limits.max_vertex_attribute_offset ||
            attribute.offset_bytes > strides[attribute.slot] || size_bytes > strides[attribute.slot] - attribute.offset_bytes) {
            throw std::invalid_argument("Vertex attribute has an invalid location, binding, or range");
        }
        locations[attribute.location] = true;
    }
}

std::shared_ptr<DeviceBuffer> require_geometry_buffer(const rhi::Device& device, const std::shared_ptr<rhi::Buffer>& buffer,
                                                       BufferUsage usage, std::size_t offset_bytes) {
    auto native = std::dynamic_pointer_cast<DeviceBuffer>(buffer);
    if (!native || &native->device() != &device || !has_usage(native->desc().usage, usage)) {
        throw std::invalid_argument("Buffer has incompatible usage, backend, or device");
    }
    if (offset_bytes >= native->desc().size_bytes) {
        throw std::invalid_argument("Buffer binding offset exceeds the allocation");
    }
    return native;
}

DeviceBuffer& require_device_buffer(const rhi::Device& device, rhi::Buffer& buffer, BufferUsage usage) {
    auto* native = dynamic_cast<DeviceBuffer*>(&buffer);
    if (!native || &native->device() != &device || !has_usage(native->desc().usage, usage)) {
        throw std::invalid_argument("Buffer has incompatible usage, backend, or device");
    }
    return *native;
}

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

void discard_attachments(bool default_framebuffer, std::uint8_t color_mask, std::uint8_t color_count, bool depth) {
    std::array<GLenum, kMaxColorAttachments + 1> attachments{};
    GLsizei count = 0;
    if (default_framebuffer) {
        if ((color_mask & 1u) != 0) attachments[count++] = GL_COLOR;
        if (depth) attachments[count++] = GL_DEPTH;
    } else {
        for (std::uint8_t i = 0; i < color_count; ++i) {
            if ((color_mask & (1u << i)) != 0) attachments[count++] = GL_COLOR_ATTACHMENT0 + i;
        }
        if (depth) attachments[count++] = GL_DEPTH_ATTACHMENT;
    }
    if (count != 0) glInvalidateFramebuffer(GL_DRAW_FRAMEBUFFER, count, attachments.data());
}

void load_attachments(const RenderingInfo& info, bool default_framebuffer) {
    std::uint8_t discard_mask = 0;
    bool any_clear_color = false;
    for (std::size_t i = 0; i < info.colors.size(); ++i) {
        if (info.colors[i].ops.load == LoadOp::DontCare) discard_mask |= static_cast<std::uint8_t>(1u << i);
        if (info.colors[i].ops.load == LoadOp::Clear) any_clear_color = true;
    }
    discard_attachments(default_framebuffer, discard_mask, static_cast<std::uint8_t>(info.colors.size()),
                        info.depth && info.depth->ops.load == LoadOp::DontCare);

    const bool clear_depth = info.depth && info.depth->ops.load == LoadOp::Clear;
    if (!any_clear_color && !clear_depth) return;

    const GLboolean scissor = glIsEnabledi(GL_SCISSOR_TEST, 0);
    if (scissor) glDisablei(GL_SCISSOR_TEST, 0);
    for (std::size_t i = 0; i < info.colors.size(); ++i) {
        if (info.colors[i].ops.load != LoadOp::Clear) continue;
        const auto slot = static_cast<GLuint>(i);
        std::array<GLboolean, 4> mask{};
        glGetBooleani_v(GL_COLOR_WRITEMASK, slot, mask.data());
        glColorMaski(slot, GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
        const auto& clear_val = info.colors[i].ops.clear.value;
        const bool uint_target = !default_framebuffer && info.colors[i].view &&
                                 is_uint_format(info.colors[i].view->image().desc().format);
        if (uint_target) {
            const glm::uvec4 uval = std::visit([](const auto& v) { return glm::uvec4(v); }, clear_val);
            glClearBufferuiv(GL_COLOR, static_cast<GLint>(i), glm::value_ptr(uval));
        } else if (std::holds_alternative<glm::ivec4>(clear_val)) {
            glClearBufferiv(GL_COLOR, static_cast<GLint>(i), glm::value_ptr(std::get<glm::ivec4>(clear_val)));
        } else {
            const glm::vec4 fval = std::visit([](const auto& v) { return glm::vec4(v); }, clear_val);
            glClearBufferfv(GL_COLOR, static_cast<GLint>(i), glm::value_ptr(fval));
        }
        glColorMaski(slot, mask[0], mask[1], mask[2], mask[3]);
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

bool needs_gl_memory_barrier(ResourceUsage before, ResourceUsage after) noexcept {
    const bool from_compute_write =
        before == ResourceUsage::ComputeShaderWrite || before == ResourceUsage::ComputeShaderReadWrite;
    const bool to_compute_access =
        after == ResourceUsage::ComputeShaderRead || after == ResourceUsage::ComputeShaderWrite ||
        after == ResourceUsage::ComputeShaderReadWrite || after == ResourceUsage::IndirectBuffer;
    return from_compute_write || to_compute_access;
}

} // namespace

void CommandBuffer::begin() {
    if (state_ != State::Initial) throw std::logic_error("Command buffer has already begun");
    state_ = State::Recording;
}

void CommandBuffer::pipeline_barrier(const BarrierBatch& barriers) {
    if (state_ != State::Recording) throw std::logic_error("Cannot record a barrier outside command recording");
    if (rendering_) throw std::logic_error("Cannot record a pipeline barrier inside begin_rendering()/end_rendering()");
    if (barriers.empty()) return;

    GLbitfield gl_bits = 0;
    for (const auto& img : barriers.images) {
        if (needs_gl_memory_barrier(img.before, img.after)) {
            gl_bits |= GL_SHADER_IMAGE_ACCESS_BARRIER_BIT | GL_TEXTURE_FETCH_BARRIER_BIT |
                       GL_FRAMEBUFFER_BARRIER_BIT | GL_TEXTURE_UPDATE_BARRIER_BIT | GL_PIXEL_BUFFER_BARRIER_BIT;
        }
    }
    for (const auto& buf : barriers.buffers) {
        if (needs_gl_memory_barrier(buf.before, buf.after)) {
            gl_bits |= GL_SHADER_STORAGE_BARRIER_BIT | GL_BUFFER_UPDATE_BARRIER_BIT | GL_COMMAND_BARRIER_BIT;
        }
    }
    if (gl_bits != 0) {
        commands_.emplace_back([gl_bits](ReplayState&) { glMemoryBarrier(gl_bits); });
    }
}

void CommandBuffer::copy_image_to_buffer(const rhi::Image& src, rhi::Buffer& dst,
                                         const ImageBufferCopyRegion& region) {
    if (state_ != State::Recording) throw std::logic_error("Cannot copy outside command recording");
    if (rendering_) throw std::logic_error("Cannot copy inside begin_rendering()/end_rendering()");
    if (&src.device() != &device_ || !has_usage(src.desc().usage, ImageUsage::TransferSource)) {
        throw std::invalid_argument("Source image must belong to the device and have TransferSource usage");
    }
    const auto& src_img = require_opengl_image(src);
    auto& dst_buf = require_device_buffer(device_, dst, BufferUsage::TransferDst);

    const auto& img_desc = src_img.desc();
    if (is_depth_format(img_desc.format)) {
        throw std::invalid_argument("copy_image_to_buffer supports color images only");
    }
    if (region.mip_level >= img_desc.mip_levels || region.array_layer >= img_desc.array_layers) {
        throw std::invalid_argument("Image copy subresource out of range");
    }
    if (region.width == 0 || region.height == 0 || region.x < 0 || region.y < 0) {
        throw std::invalid_argument("Image copy region must be non-empty and non-negative");
    }
    const auto mip_w = std::max(1u, img_desc.extent.width >> region.mip_level);
    const auto mip_h = std::max(1u, img_desc.extent.height >> region.mip_level);
    if (static_cast<std::uint32_t>(region.x) + region.width > mip_w ||
        static_cast<std::uint32_t>(region.y) + region.height > mip_h) {
        throw std::invalid_argument("Image copy region exceeds mip bounds");
    }
    const auto fmt = image_format_info(img_desc.format);
    const auto required_bytes = static_cast<std::size_t>(region.width) * region.height * fmt.bytes_per_pixel;
    if (region.buffer_offset_bytes > dst_buf.desc().size_bytes ||
        required_bytes > dst_buf.desc().size_bytes - region.buffer_offset_bytes) {
        throw std::invalid_argument("Image copy exceeds destination buffer size");
    }

    commands_.emplace_back([&src_img, &dst_buf, region, fmt](ReplayState&) {
        GLint prev_pack_alignment = 4;
        GLint prev_pack_row_length = 0;
        glGetIntegerv(GL_PACK_ALIGNMENT, &prev_pack_alignment);
        glGetIntegerv(GL_PACK_ROW_LENGTH, &prev_pack_row_length);
        glPixelStorei(GL_PACK_ALIGNMENT, 1);
        glPixelStorei(GL_PACK_ROW_LENGTH, 0);
        glBindBuffer(GL_PIXEL_PACK_BUFFER, dst_buf.native_buffer());
        glGetTextureSubImage(src_img.native_texture(),
                             static_cast<GLint>(region.mip_level),
                             region.x, region.y, static_cast<GLint>(region.array_layer),
                             static_cast<GLsizei>(region.width), static_cast<GLsizei>(region.height), 1,
                             fmt.pixel_format, fmt.pixel_type,
                             static_cast<GLsizei>(dst_buf.desc().size_bytes - region.buffer_offset_bytes),
                             reinterpret_cast<void*>(region.buffer_offset_bytes));
        glBindBuffer(GL_PIXEL_PACK_BUFFER, 0);
        glPixelStorei(GL_PACK_ALIGNMENT, prev_pack_alignment);
        glPixelStorei(GL_PACK_ROW_LENGTH, prev_pack_row_length);
    });
}

void CommandBuffer::generate_mipmaps(rhi::Image& image) {
    if (state_ != State::Recording) throw std::logic_error("Cannot generate mipmaps outside command recording");
    if (rendering_) throw std::logic_error("Cannot generate mipmaps inside begin_rendering()/end_rendering()");
    const auto& native_image = require_opengl_image(image);
    if (&native_image.device() != &device_) {
        throw std::invalid_argument("Image belongs to another device");
    }
    const auto& desc = native_image.desc();
    if (is_depth_format(desc.format) || is_compressed_format(desc.format) || !has_usage(desc.usage, ImageUsage::Sampled) ||
        !has_usage(desc.usage, ImageUsage::TransferDestination)) {
        throw std::invalid_argument("Mipmap generation requires an uncompressed sampled color transfer-destination image");
    }
    if (desc.mip_levels > 1) {
        commands_.emplace_back([&native_image](ReplayState&) {
            glGenerateTextureMipmap(native_image.native_texture());
        });
    }
}

void CommandBuffer::begin_rendering(RenderingInfo info) {
    if (info.colors.empty() && !info.depth) throw std::invalid_argument("Rendering requires an attachment");
    if (info.colors.size() > kMaxColorAttachments) {
        throw std::invalid_argument("Color attachment count exceeds kMaxColorAttachments");
    }
    if (info.window_output) {
        if (info.colors.size() > 1) {
            throw std::invalid_argument("Window output supports at most one color attachment");
        }
    } else {
        std::optional<std::uint32_t> expected_samples;
        for (const auto& color : info.colors) {
            validate_attachment(device_, info, color.view.get(), ImageViewUsage::ColorAttachment);
            const auto samples = color.view->image().desc().samples;
            if (!expected_samples) {
                expected_samples = samples;
            } else if (*expected_samples != samples) {
                throw std::invalid_argument("Rendering attachments must have matching sample counts");
            }
        }
        if (info.depth) {
            validate_attachment(device_, info, info.depth->view.get(), ImageViewUsage::DepthStencilAttachment);
            const auto samples = info.depth->view->image().desc().samples;
            if (expected_samples && *expected_samples != samples) {
                throw std::invalid_argument("Rendering attachments must have matching sample counts");
            }
        }
    }
    record_rendering(std::move(info), info.window_output);
}

void CommandBuffer::record_rendering(RenderingInfo info, bool default_framebuffer) {
    if (state_ != State::Recording || rendering_) throw std::logic_error("Cannot begin rendering at this point");
    validate_size(device_, info.width, info.height);
    std::uint8_t discard_color_mask = 0;
    for (std::size_t i = 0; i < info.colors.size(); ++i) {
        if (info.colors[i].ops.store == StoreOp::DontCare) {
            discard_color_mask |= static_cast<std::uint8_t>(1u << i);
        }
    }
    const RenderingEnd end{
        .default_framebuffer = default_framebuffer,
        .discard_color_mask  = discard_color_mask,
        .color_count         = static_cast<std::uint8_t>(info.colors.size()),
        .discard_depth       = info.depth && info.depth->ops.store == StoreOp::DontCare,
    };
    commands_.emplace_back([info = std::move(info), default_framebuffer](ReplayState& state) {
        if (!info.debug_name.empty()) state.debug_scope.emplace(info.debug_name.c_str());
        if (default_framebuffer) {
            FrameBuffer::unbind();
        } else {
            std::array<const rhi::ImageView*, kMaxColorAttachments> color_views{};
            for (std::size_t i = 0; i < info.colors.size(); ++i) {
                color_views[i] = info.colors[i].view.get();
            }
            state.framebuffer.set_rendering_attachments(
                std::span<const rhi::ImageView* const>{ color_views.data(), info.colors.size() },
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
        discard_attachments(end.default_framebuffer, end.discard_color_mask, end.color_count, end.discard_depth);
        if (!end.default_framebuffer) {
            FrameBuffer::unbind();
            state.framebuffer.set_rendering_attachments({}, nullptr);
        }
        glDisable(GL_SCISSOR_TEST);
        state.debug_scope.reset();
    });
    rendering_.reset();
    vertex_layout_bindings_.reset();
    topology_ = PrimitiveTopology::Triangles;
    vertex_buffers_.clear();
    index_buffer_ = {};
}

void CommandBuffer::end() {
    if (state_ != State::Recording || rendering_) throw std::logic_error("Cannot finish recording at this point");
    state_ = State::Executable;
}

void CommandBuffer::require_rendering() const {
    if (!rendering_) throw std::logic_error("Command requires an active rendering scope");
}

void CommandBuffer::bind_pipeline(rhi::GraphicsPipeline& pipeline) {
    require_rendering();
    auto& native = require_opengl_graphics_pipeline(pipeline);
    validate_vertex_layout(native.desc().vertex_layout, device_.limits());
    auto bindings = native.desc().vertex_layout.bindings;
    commands_.emplace_back([&native, attributes = native.desc().vertex_layout.attributes](ReplayState& state) {
        if (!state.vertex_array) {
            state.vertex_array.emplace();
            if (!state.vertex_array->valid()) throw std::runtime_error("Could not create OpenGL vertex array");
        }
        const auto vao = state.vertex_array->id();
        for (const auto location : state.enabled_attributes) glDisableVertexArrayAttrib(vao, location);
        state.enabled_attributes.clear();
        for (const auto& attribute : attributes) {
            const auto fmt = vertex_attribute_format(attribute.format);
            glVertexArrayAttribFormat(vao, attribute.location, fmt.components, fmt.type,
                                      fmt.normalized, attribute.offset_bytes);
            glVertexArrayAttribBinding(vao, attribute.location, attribute.slot);
            glEnableVertexArrayAttrib(vao, attribute.location);
            state.enabled_attributes.push_back(attribute.location);
        }
        native.state().apply();
        native.program().use();
    });
    vertex_layout_bindings_ = std::move(bindings);
    topology_ = native.desc().topology;
}

void CommandBuffer::bind_compute_pipeline(rhi::ComputePipeline& pipeline) {
    if (state_ != State::Recording) throw std::logic_error("Cannot bind compute pipeline outside command recording");
    if (rendering_) throw std::logic_error("Cannot bind compute pipeline inside begin_rendering()/end_rendering()");
    auto& native = require_opengl_compute_pipeline(pipeline);
    commands_.emplace_back([&native](ReplayState&) {
        native.program().use();
    });
}

void CommandBuffer::set_scissor(std::int32_t x, std::int32_t y, std::uint32_t width, std::uint32_t height) {
    require_rendering();
    commands_.emplace_back([x, y, width, height](ReplayState&) {
        glEnable(GL_SCISSOR_TEST);
        glScissor(x, y, static_cast<GLsizei>(width), static_cast<GLsizei>(height));
    });
}

void CommandBuffer::bind_uniform_buffer(std::uint32_t binding, rhi::Buffer& buffer,
                                         std::size_t offset_bytes, std::size_t size_bytes) {
    if (state_ != State::Recording) throw std::logic_error("Cannot bind uniform buffer outside command recording");
    auto& native = require_device_buffer(device_, buffer, BufferUsage::Uniform);
    const auto total = native.desc().size_bytes;
    if (offset_bytes >= total) throw std::invalid_argument("Uniform buffer offset exceeds the allocation");
    if (offset_bytes % device_.limits().uniform_buffer_offset_alignment != 0) {
        throw std::invalid_argument("Uniform buffer offset is misaligned");
    }
    const auto range = size_bytes == 0 ? total - offset_bytes : size_bytes;
    if (range == 0 || offset_bytes + range > total) {
        throw std::invalid_argument("Uniform buffer range exceeds the allocation");
    }
    commands_.emplace_back([&native, binding, offset_bytes, range](ReplayState&) {
        glBindBufferRange(GL_UNIFORM_BUFFER, static_cast<GLuint>(binding), native.native_buffer(),
                           static_cast<GLintptr>(offset_bytes), static_cast<GLsizeiptr>(range));
    });
}

void CommandBuffer::update_buffer(rhi::Buffer& buffer, std::span<const std::byte> bytes,
                                  std::size_t offset_bytes) {
    if (state_ != State::Recording) throw std::logic_error("Cannot update a buffer outside recording");
    auto& native = require_device_buffer(device_, buffer, BufferUsage::Uniform);
    const auto total = native.desc().size_bytes;
    if (offset_bytes > total || bytes.size() > total - offset_bytes) {
        throw std::invalid_argument("Buffer update exceeds the allocation");
    }
    if (bytes.empty()) return;
    commands_.emplace_back([&native, data = std::vector<std::byte>(bytes.begin(), bytes.end()),
                            offset_bytes](ReplayState&) {
        native.upload(data, offset_bytes);
    });
}

void CommandBuffer::bind_sampled_image(std::uint32_t slot, const rhi::ImageView& view,
                                       const rhi::Sampler& sampler) {
    if (state_ != State::Recording) throw std::logic_error("Cannot bind sampled image outside command recording");
    if (&view.device() != &device_ || &sampler.device() != &device_ || view.desc().kind != ImageViewUsage::Sampled) {
        throw std::invalid_argument("Sampled image and sampler must belong to the command buffer's device");
    }
    const auto& image_view = require_opengl_image_view(view);
    const auto& native_sampler = require_opengl_sampler(sampler);
    commands_.emplace_back([slot, &image_view, &native_sampler](ReplayState&) {
        glBindTextureUnit(slot, image_view.native_texture());
        glBindSampler(slot, native_sampler.native_sampler());
    });
}

void CommandBuffer::bind_storage_image(std::uint32_t slot, const rhi::ImageView& view) {
    if (state_ != State::Recording) throw std::logic_error("Cannot bind storage image outside command recording");
    if (rendering_) throw std::logic_error("Cannot bind storage image inside begin_rendering()/end_rendering()");
    if (&view.device() != &device_ || view.desc().kind != ImageViewUsage::Storage) {
        throw std::invalid_argument("Storage image view must belong to the command buffer's device and have Storage kind");
    }
    const auto& image_view = require_opengl_image_view(view);
    const auto info = image_format_info(image_view.desc().format);
    const GLboolean layered = (image_view.desc().type == ImageViewType::Cube ||
                               image_view.desc().range.array_layer_count > 1) ? GL_TRUE : GL_FALSE;
    commands_.emplace_back([slot, &image_view, layered, internal_format = info.internal_format](ReplayState&) {
        glBindImageTexture(slot, image_view.native_texture(), 0, layered, 0, GL_READ_WRITE, internal_format);
    });
}

void CommandBuffer::bind_vertex_buffer(std::uint32_t slot, std::shared_ptr<rhi::Buffer> buffer, std::size_t offset_bytes) {
    require_rendering();
    if (slot >= device_.limits().max_vertex_bindings) throw std::invalid_argument("Invalid vertex buffer slot");
    auto native = require_geometry_buffer(device_, buffer, BufferUsage::Vertex, offset_bytes);
    if (slot >= vertex_buffers_.size()) vertex_buffers_.resize(static_cast<std::size_t>(slot) + 1);
    vertex_buffers_[slot] = { std::move(native), offset_bytes };
}

void CommandBuffer::bind_index_buffer(std::shared_ptr<rhi::Buffer> buffer, IndexType type, std::size_t offset_bytes) {
    require_rendering();
    auto native = require_geometry_buffer(device_, buffer, BufferUsage::Index, offset_bytes);
    if (offset_bytes % index_element_size(type) != 0) throw std::invalid_argument("Index buffer offset is misaligned");
    index_buffer_ = { std::move(native), offset_bytes };
    index_type_ = type;
}

void CommandBuffer::draw(std::uint32_t vertex_count, std::uint32_t first_vertex) {
    require_rendering();
    if (vertex_count == 0) return;
    if (!vertex_layout_bindings_) {
        throw std::logic_error("Draw requires a bound pipeline");
    }
    if (vertex_count > static_cast<std::uint32_t>(std::numeric_limits<GLsizei>::max()) ||
        first_vertex > static_cast<std::uint32_t>(std::numeric_limits<GLint>::max())) {
        throw std::invalid_argument("Draw vertex range exceeds GL limits");
    }

    struct DrawVertexBinding {
        VertexBinding layout;
        BufferBinding buffer;
    };
    std::vector<DrawVertexBinding> vertices;
    vertices.reserve(vertex_layout_bindings_->size());
    for (const auto& binding : *vertex_layout_bindings_) {
        if (binding.slot >= vertex_buffers_.size() || !vertex_buffers_[binding.slot].buffer) {
            throw std::logic_error("Draw is missing a vertex buffer required by the pipeline");
        }
        const auto& buf = vertex_buffers_[binding.slot];
        if (binding.stride_bytes > 0) {
            const auto available = (buf.buffer->desc().size_bytes - buf.offset_bytes) / binding.stride_bytes;
            if (first_vertex > available || vertex_count > available - first_vertex) {
                throw std::invalid_argument("Draw exceeds vertex buffer range");
            }
        }
        vertices.push_back({ binding, buf });
    }
    const GLenum primitive = gl_topology(topology_);
    commands_.emplace_back([vertices = std::move(vertices), primitive, first_vertex, vertex_count](ReplayState& state) {
        const auto& vao = *state.vertex_array;
        for (const auto& binding : vertices) {
            glVertexArrayVertexBuffer(vao.id(), binding.layout.slot, binding.buffer.buffer->native_buffer(),
                                      static_cast<GLintptr>(binding.buffer.offset_bytes),
                                      static_cast<GLsizei>(binding.layout.stride_bytes));
        }
        vao.bind();
        glDrawArrays(primitive, static_cast<GLint>(first_vertex), static_cast<GLsizei>(vertex_count));
    });
}

void CommandBuffer::draw_indexed(std::uint32_t index_count, std::uint32_t first_index, std::int32_t base_vertex) {
    require_rendering();
    if (index_count == 0) return;
    if (!vertex_layout_bindings_ || !index_buffer_.buffer) {
        throw std::logic_error("Indexed draws require a pipeline and an index buffer");
    }
    const auto element_size = index_element_size(index_type_);
    const auto available_indices = (index_buffer_.buffer->desc().size_bytes - index_buffer_.offset_bytes) / element_size;
    if (index_count > static_cast<std::uint32_t>(std::numeric_limits<GLsizei>::max()) ||
        first_index > available_indices || index_count > available_indices - first_index) {
        throw std::invalid_argument("Indexed draw exceeds the index range");
    }

    struct DrawVertexBinding {
        VertexBinding layout;
        BufferBinding buffer;
    };
    std::vector<DrawVertexBinding> vertices;
    vertices.reserve(vertex_layout_bindings_->size());
    for (const auto& binding : *vertex_layout_bindings_) {
        if (binding.slot >= vertex_buffers_.size() || !vertex_buffers_[binding.slot].buffer) {
            throw std::logic_error("Indexed draw is missing a vertex buffer required by the pipeline");
        }
        vertices.push_back({ binding, vertex_buffers_[binding.slot] });
    }
    const GLenum native_type = index_type_ == IndexType::Uint16 ? GL_UNSIGNED_SHORT : GL_UNSIGNED_INT;
    const GLenum primitive   = gl_topology(topology_);
    const auto index_offset  = index_buffer_.offset_bytes + first_index * element_size;
    commands_.emplace_back([vertices = std::move(vertices), index = index_buffer_.buffer,
                            primitive, native_type, index_offset, index_count, base_vertex](ReplayState& state) {
        const auto& vao = *state.vertex_array;
        for (const auto& binding : vertices) {
            glVertexArrayVertexBuffer(vao.id(), binding.layout.slot, binding.buffer.buffer->native_buffer(),
                                      static_cast<GLintptr>(binding.buffer.offset_bytes),
                                      static_cast<GLsizei>(binding.layout.stride_bytes));
        }
        glVertexArrayElementBuffer(vao.id(), index->native_buffer());
        vao.bind();
        glDrawElementsBaseVertex(primitive, static_cast<GLsizei>(index_count), native_type,
                                 reinterpret_cast<const void*>(index_offset), base_vertex);
    });
}

void CommandBuffer::dispatch(std::uint32_t groups_x, std::uint32_t groups_y, std::uint32_t groups_z) {
    if (state_ != State::Recording) throw std::logic_error("Cannot dispatch outside command recording");
    if (rendering_) throw std::logic_error("Cannot dispatch inside begin_rendering()/end_rendering()");
    if (groups_x == 0 || groups_y == 0 || groups_z == 0) return;
    commands_.emplace_back([groups_x, groups_y, groups_z](ReplayState&) {
        glDispatchCompute(groups_x, groups_y, groups_z);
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
        framebuffer.set_rendering_attachments({}, nullptr);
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
