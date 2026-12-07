# `vulchovy::render::fg` Frame Graph 速查

## 核心组件

- **`FrameGraph`**（`include/render/frame_graph/frame_graph.h`）：
  - `import_image` / `import_buffer` / `import_backbuffer`：导入外部资源。
  - `add_graphics_pass<PassData>(name, setup, execute)`：声明式图形 Pass，自动发射前置 Barrier、调用 `begin_rendering()` / `end_rendering()` 并优化 `StoreOp::DontCare`。
  - `add_pass<PassData>(name, setup, execute)`：通用 Pass（用于 Compute、Transfer/Readback、ImGui 等自定义录制）。
  - `compile()` → 5 阶段编译：稳定 Kahn 拓扑排序 → 死 Pass 裁剪 → 生命周期与 Usage 推导 → `TransientPool` 分配与帧内 Aliasing → Per-Subresource Barrier 合并与 `RenderingInfo` 构建。
  - `execute(RenderContext&)` / `dump_graphviz()`。
- **`Blackboard`**（`include/render/frame_graph/blackboard.h`）：跨 Pass 强类型 O(1) 数据黑板；内置场景契约（`MainTargetData`、`ShadowData`）定义在 `include/render/render_blackboard.h`。
- **`TransientPool`**（`include/render/frame_graph/transient_pool.h`）：跨帧 `rhi::Image` / `rhi::Buffer` 池化、帧内对象复用、TTL 延迟淘汰（走 `Frame::defer_release`）与 `ImageView` 缓存。
- **`Resources` & `RenderContext`**：Execute 回调签名统一为 `(const PassData&, const fg::Resources&, RenderContext&)`；`Resources` 校验访问权限并提供 `sampled_view()` 与 `attachment_formats()`，`RenderContext` 提供 `commands()`、`device()`、`push_uniform()`、`defer_release()`。
