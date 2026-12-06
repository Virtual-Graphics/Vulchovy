#include "render/pipeline/pipeline.h"

#include "rhi/device.h"
#include "rhi/log.h"
#include "render/pipeline/forward_pass.h"
#include "render/pipeline/shadow_pass.h"
#include "render/pipeline/sprite_pass.h"
#include "render/render_data.h"
#include "render/renderer.h"
#include "render/resources/texture.h"

#include <algorithm>
#include <stdexcept>

namespace vulchovy::render {

Pipeline::Pipeline(rhi::Device& device, ResourceManager& resources)
    : resources_(resources)
{
    passes_.push_back(std::make_unique<ShadowPass>(device));
    passes_.push_back(std::make_unique<ForwardPass>(device));
    passes_.push_back(std::make_unique<SpritePass>(device));
}

void Pipeline::prepare(const RenderData& data) {
    // --- Resolve handles to GPU resource pointers ---
    meshes_.clear();
    for (const auto& m : data.meshes_) {
        const auto* mesh = resources_.find_mesh(m.mesh_);
        const auto* mat  = resources_.find_material(m.material_);
        if (!mesh || !mat) {
            rhi::log::error("Render item references an invalid resource (mesh: {}, material: {})",
                            m.mesh_.value_, m.material_.value_);
            throw std::invalid_argument("Render item references an invalid resource");
        }
        meshes_.push_back({ mesh, mat, m.world_transform_ });
    }

    sprites_.clear();
    for (const auto& s : data.sprites_) {
        const Texture* tex = nullptr;
        if (s.texture_.value_ != 0) {
            tex = resources_.find_texture(s.texture_);
            if (!tex) {
                rhi::log::error("Sprite references an invalid texture: {}", s.texture_.value_);
                throw std::invalid_argument("Sprite references an invalid texture");
            }
        }
        sprites_.push_back({
            tex,
            s.color_, s.uv_rect_, s.pivot_,
            { s.flip_x_ ? 1.0f : 0.0f, s.flip_y_ ? 1.0f : 0.0f },
            s.sorting_order_,
            s.world_transform_,
        });
    }

    // Sprites sorted by sorting_order (stable preserves scene order for equal keys).
    std::stable_sort(sprites_.begin(), sprites_.end(),
        [](const SpriteDraw& a, const SpriteDraw& b) {
            return a.sorting_order < b.sorting_order;
        });
}

void Pipeline::record(RenderContext& render, const RenderData& data, const RenderAttachments* attachments,
                      std::uint32_t width, std::uint32_t height)
{
    PassContext ctx{
        .data_         = data,
        .render_       = render,
        .commands_     = render.commands(),
        .attachments_  = attachments,
        .output_width_ = width,
        .output_height_= height,
        .meshes        = meshes_,
        .sprites       = sprites_,
    };
    for (const auto& pass : passes_) {
        if (!pass->enabled(data)) continue;
        pass->execute(ctx);
    }
}

} // namespace vulchovy::render
