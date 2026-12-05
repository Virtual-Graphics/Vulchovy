#pragma once

#include "rhi/opengl/object.h"
#include "rhi/sampler.h"

namespace vulchovy::rhi::gl {

class Sampler final : public rhi::Sampler, private Object {
public:
    Sampler(const rhi::Device& device, const SamplerDesc& desc);

    Sampler(const Sampler&) = delete;
    Sampler& operator=(const Sampler&) = delete;
    Sampler(Sampler&&) = delete;
    Sampler& operator=(Sampler&&) = delete;

    const SamplerDesc& desc() const noexcept override { return desc_; }
    const rhi::Device& device() const noexcept override { return *device_; }
    GLuint native_sampler() const noexcept { return id_; }

private:
    const rhi::Device* device_;
    SamplerDesc desc_;
};

const Sampler& require_opengl_sampler(const rhi::Sampler& sampler);

} // namespace vulchovy::rhi::gl
