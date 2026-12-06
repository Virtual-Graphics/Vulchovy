# 04. 实战模式与调试指南

本文展示如何使用 `vulchovy::render::fg` 编写常见高级渲染特性，以及如何排查图依赖问题。

---

## 1. 标准 Graphics Pass（黑板 + PSO 缓存）

以 `ShadowPass` 与 `ForwardPass` 为例：

```cpp
// 1) ShadowPass：创建 Transient 阴影图并写入黑板
graph.add_graphics_pass<PassData>("ShadowPass",
    [&](fg::GraphicsBuilder& builder, PassData& data) {
        data.light_view_proj = lvp;
        const auto shadow_map = builder.create_image("ShadowMap", {
            .dimension = rhi::ImageDimension::D2,
            .format    = rhi::ImageFormat::D32Float,
            .extent    = { map_size, map_size, 1 },
        });
        builder.write_depth(shadow_map, { .load = rhi::LoadOp::Clear, .clear = 1.0f });
        blackboard.set<ShadowData>(ShadowData{ .shadow_map = shadow_map, .light_view_proj = lvp });
    },
    [this, scene](const PassData& data, const fg::Resources& res, RenderContext& ctx) {
        auto& cmd = ctx.commands();
        cmd.bind_pipeline(get_or_create_pipeline(ctx.device(), res.attachment_formats()));
        ctx.push_uniform(kSceneBinding, ShadowSceneUBO{ data.light_view_proj });
        // ... draw meshes
    });

// 2) ForwardPass：可选读取 ShadowData，并输出到 MainTargetData
graph.add_graphics_pass<PassData>("ForwardPass",
    [&](fg::GraphicsBuilder& builder, PassData& data) {
        if (const auto* shadow = blackboard.try_get<ShadowData>()) {
            data.shadow_map      = builder.read(shadow->shadow_map, rhi::ResourceUsage::FragmentShaderRead);
            data.light_view_proj = shadow->light_view_proj;
        }
        const auto& main = blackboard.get<MainTargetData>();
        builder.write_color(0, main.color, { .load = rhi::LoadOp::Clear, .clear = clear_color });
        builder.write_depth(main.depth, { .load = rhi::LoadOp::Clear, .clear = 1.0f });
    },
    [this, scene](const PassData& data, const fg::Resources& res, RenderContext& ctx) {
        auto& cmd = ctx.commands();
        cmd.bind_pipeline(get_or_create_pipeline(ctx.device(), res.attachment_formats()));
        if (data.shadow_map) {
            cmd.bind_sampled_image(kShadowMapSlot, res.sampled_view(data.shadow_map), *shadow_sampler_);
        }
        // ... draw meshes
    });
```

---

## 2. CSM 级联阴影数组（`subresource_layer`）

多个 Pass 写同一张 `Texture2DArray` 的不同 `layer`，随后一个 Pass 整体采样：

```cpp
fg::ImageHandle csm{};
for (std::uint32_t layer = 0; layer < 4; ++layer) {
    graph.add_graphics_pass<CascadeData>("Cascade" + std::to_string(layer),
        [&, layer](fg::GraphicsBuilder& b, CascadeData& d) {
            if (layer == 0) {
                csm = b.create_image("CSM", {
                    .format       = rhi::ImageFormat::D32Float,
                    .extent       = { 2048, 2048, 1 },
                    .array_layers = 4,
                });
            }
            b.write_depth(csm, { .load = rhi::LoadOp::Clear, .clear = 1.0f }, fg::subresource_layer(layer));
        },
        [&](const CascadeData& d, const fg::Resources&, RenderContext& ctx) { /* draw cascade */ });
}

// 下游读取全部 4 层：自动保留所有 4 个 Cascade Pass 并合并为 1 条 layerCount=4 的 Barrier
// res.sampled_view(csm) 自动返回 ImageViewType::D2Array
```

---

## 3. Bloom 同图 Mip 降采样链（`subresource_mip`）

同一张多级 Mip 图像，逐级从 `mip - 1` 读取并写入 `mip`：

```cpp
for (std::uint32_t mip = 1; mip < mip_count; ++mip) {
    graph.add_graphics_pass<BloomData>("DownsampleMip" + std::to_string(mip),
        [&, mip](fg::GraphicsBuilder& b, BloomData&) {
            b.read(bloom, rhi::ResourceUsage::FragmentShaderRead, fg::subresource_mip(mip - 1));
            b.write_color(0, bloom, { .load = rhi::LoadOp::DontCare }, fg::subresource_mip(mip));
        },
        [&, mip](const BloomData&, const fg::Resources& res, RenderContext& ctx) {
            // RenderArea 宽高已由编译器自动缩放到 max(1u, extent >> mip)
            const auto& prev_mip = res.sampled_view(bloom, fg::subresource_mip(mip - 1));
            ...
        });
}
```

---

## 4. TAA 跨帧持久历史（`export_image` + `PersistentImage`）

```cpp
// 成员持久状态：fg::PersistentImage history_;
renderer.execute_graph([&](fg::FrameGraph& fg, fg::Blackboard& bb) {
    fg::ImageHandle prev_history{};
    if (history_ && history_.image->desc().extent == current_extent) {
        prev_history = fg.import_image("TAAHistory", history_);
    }

    fg::ImageHandle curr_history{};
    fg.add_graphics_pass<TAAData>("TAAPass",
        [&](fg::GraphicsBuilder& b, TAAData& d) {
            if (prev_history) d.history = b.read(prev_history, rhi::ResourceUsage::FragmentShaderRead);
            curr_history = b.create_image("TAAOut", { .format = rhi::ImageFormat::RGBA16Float, .extent = current_extent });
            b.write_color(0, curr_history, { .load = rhi::LoadOp::DontCare });
        },
        [&](const TAAData& d, const fg::Resources& res, RenderContext& ctx) { /* resolve */ });

    // 帧末把 curr_history 零拷贝移交给 history_，下帧直接作为 FragmentShaderRead 导入
    fg.export_image(curr_history, history_, rhi::ResourceUsage::FragmentShaderRead);
});
```

---

## 5. 上层应用扩展（Editor / 自定义 Pass）

`Renderer` 同时提供两种扩展方式：
- **在默认场景管线上追加 Pass**：使用 `RenderHooks::after_scene`：
  ```cpp
  RenderHooks hooks;
  hooks.after_scene = [&](fg::FrameGraph& fg, fg::Blackboard& bb) {
      const auto& main = bb.get<MainTargetData>();
      // 插入 Grid / Gizmo / Outline Pass，直接共享场景深度
  };
  renderer.render(scene_data, viewport_attachments, hooks);
  ```
- **完全自定义整帧图**：使用 `Renderer::execute_graph()` + `Renderer::add_scene_passes()`：
  ```cpp
  renderer.begin_frame();
  renderer.execute_graph([&](fg::FrameGraph& fg, fg::Blackboard& bb) {
      bb.add<MainTargetData>(import_render_attachments(fg, "Viewport", viewport_attachments));
      renderer.add_scene_passes(fg, bb, scene_data);
      // 可继续追加 Picking / PostProcess / ImGui Pass，共享同一个 TransientPool 与 UniformArena
  });
  renderer.end_frame();
  ```

---

## 6. 使用 `dump_graphviz()` 可视化调试

在 `graph.compile()` 之后调用 `graph.dump_graphviz()` 可导出标准 GraphViz DOT 文本：
- **蓝色实线方框**：活跃 Pass（带执行序号 `#exec_order` 与前置 Barrier 数量）
- **灰色虚线方框**：被裁剪的死 Pass（标有 `CULLED`）
- **黄色椭圆**：`Transient` 图像（显示 `[first_pass..last_pass]` 生命周期区间、以及 `ALIASED` / `EXPORTED` 标记）
- **绿色椭圆**：`Imported` / `Backbuffer` 图像
- **红色箭头 / 蓝色箭头**：写操作 / 读操作及其语义化 `ResourceUsage` 标签
