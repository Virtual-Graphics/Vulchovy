# 03. 五阶段编译器原理

`FrameGraph::compile()` 位于 `src/render/frame_graph/compiler.cpp`，严格按以下 5 个阶段依次执行。

```text
  Stage 1: topological_sort()              -> 稳定 Kahn 拓扑排序 + 环检测
  Stage 2: cull_dead_passes()              -> 反向 BFS 死 Pass/死资源裁剪
  Stage 3: analyze_lifetimes()             -> 活跃区间 [first_pass, last_pass] + Usage 推导
  Stage 4: allocate_transients()           -> 池化分配 + 帧内 Aliasing + Export 剥离
  Stage 5: synthesize_barriers_and_rendering() -> Subresource Barrier 合并 + RenderingInfo + StoreOp 优化
```

---

## Stage 1：稳定 Kahn 拓扑排序（`topological_sort`）

- **输入**：Setup 阶段由 `SubresourceTracker` 记录的 `PassNode::dependencies`（前驱列表）。
- **算法**：计算每个 Pass 的入度 `in_degree`，使用 **最小堆 `std::priority_queue<..., std::greater<>>`** 维护当前所有入度为 0 的就绪 Pass。
- **为什么用最小堆而不是普通队列**：最小堆每次优先弹出原始注册 ID 最小的 Pass，在满足所有数据依赖的前提下最大程度保留用户的声明顺序，保证编译结果 **100% 确定性**。
- **环检测**：若最终输出的 `topo_order.size() != pass_count`，说明图中存在循环依赖，立即抛出 `std::logic_error`。

---

## Stage 2：反向死 Pass 裁剪（`cull_dead_passes`）

- **种子集（Roots）**：以下 Pass 无条件标记为存活：
  1. 显式调用过 `builder.set_side_effect(true)` 的 Pass；
  2. 写入了 `Imported` 资源、`Backbuffer` 资源、或带 `export_image()` 标记资源的 Pass。
- **传播**：从所有种子 Pass 出发，沿 `dependencies` 反向 BFS 标记所有上游生产者为 `live = true`。
- **输出**：按 `topo_order` 顺序过滤出所有 `live == true` 的 Pass，写入 `compiled_passes_` 并分配连续执行索引 `exec_order = 0..M-1`。被裁剪的 Pass 仍保留在 `passes_` 中以便 `dump_graphviz()` 灰框展示，但不会分配任何资源或录制任何命令。

---

## Stage 3：生命周期分析与 Usage 推导（`analyze_lifetimes`）

按 `compiled_passes_` 执行序（`exec_idx = 0..M-1`）遍历每个活跃 Pass 的 `image_accesses` 和 `buffer_accesses`：
- 更新每个被引用资源的 `first_pass` 与 `last_pass`；
- 将 `rhi::usage_to_image_usage(acc.usage)` / `usage_to_buffer_usage(acc.usage)` 累加入 `v.inferred_usage`（**只统计活跃 Pass**，防止被裁剪掉的 Pass 污染最终资源标志）。
- 为每个活跃的 `Transient` 资源登记其出生点（`passes[first_pass].realize_*`）与死亡点（`passes[last_pass].release_*`）。

---

## Stage 4：瞬态资源分配与帧内 Aliasing（`allocate_transients`）

按 `exec_idx = 0..M-1` 模拟时间线推进：
1. **出生（Realize）**：对 `pass.realize_images` / `realize_buffers`，以 `inferred_usage | extra_usage` 组装完整描述符，向 `TransientPool` 申请物理对象。如果该物理 `rhi::Image*` 在本帧前面已经出现过，标记 `v.aliased_in_frame = true`。
2. **死亡（Release）**：在同一个 Pass 的末尾，遍历 `pass.release_images` / `release_buffers`：
   - 若资源**未设置 `export_target`**，立即调用 `pool.release_image()` 归还物理对象，使其可以被后续同规格的 Transient 资源立即复用；
   - 若资源**设置了 `export_target`**，不归还给池子，保留所有权直到 `execute()` 结束时移交给 `PersistentImage`。

---

## Stage 5：Barrier 合成、`RenderingInfo` 构建与 `StoreOp` 优化（`synthesize_barriers_and_rendering`）

这是最贴近 Vulkan 1.3 Synchronization2 与 Dynamic Rendering 的阶段。

### 5a. 物理状态机初始化
以真实物理资源指针（`const rhi::Image*` / `const rhi::Buffer*`）为 Key 维护每个 Subresource 的当前运行时状态：
```cpp
struct PhysicalSubState {
    rhi::ResourceUsage usage            = rhi::ResourceUsage::Undefined;
    std::uint16_t      owner_virtual_id = kInvalidResourceIndex;
};
```
- `Imported` 资源使用其传入的 `initial_usage` 和自身虚拟 ID 作为初始状态。
- `Transient` 资源初始状态为 `Undefined`、`owner_virtual_id = kInvalidResourceIndex`。

### 5b. Per-Pass Subresource Barrier 合成与合并
遍历每个活跃 Pass：
1. 汇总该 Pass 对每张物理图像每个 `(mip, layer)` 的目标状态 `req`（若同一 Pass 对同一 Subresource 多次只读，尝试通过 `rhi::merge_compatible_read_usage()` 合并，例如 `DepthStencilReadOnly` + `FragmentShaderRead` 合并为 `DepthStencilReadOnlyAndFragmentRead`）。
2. 比对物理状态 `phys` 与目标状态 `req`：
   - `new_own = (phys.owner_virtual_id != img_idx)`；
   - `discard = (v.origin == ResourceOrigin::Transient) && new_own`（首次使用或帧内 Alias 接管物理图像时，Vulkan 侧可直接从 `UNDEFINED` layout 转换并丢弃旧内容，同时保留 `phys.usage` 作为执行屏障的 `before` stage/access 同步点以防止 WAR 竞态）；
   - `waw = is_write_usage(phys.usage) && is_write_usage(req)`。
   - 若满足 `discard || phys.usage != req || waw`，则记录一条子资源转换并更新 `phys`。
3. **Barrier 合并（`coalesce_image_barriers`）**：
   - 先在同一 `layer` 内合并连续且参数完全一致的 `mip`；
   - 再合并连续且 `mip` 跨度与参数完全一致的 `layer`。
   - 典型效果：CSM 4 个级联各写完一个 layer 后，`ForwardPass` 一次性读取全部 4 层时，自动合并成 **1 条 `array_layer_count = 4` 的 `ImageBarrier`**。

### 5c. Graphics Pass `RenderingInfo` 与 `StoreOp` 优化
- 校验并按槽位 `0..N-1` 连续排序颜色附件，禁止在同一个 Pass 内混用 `Backbuffer` 与离屏附件。
- 根据附件指定的 `base_mip_level` 自动计算 RenderArea 宽高：`max(1u, extent >> base_mip_level)`，并校验所有附件尺寸与 `samples` 一致。
- **`StoreOp::DontCare` 自动优化**：如果附件是 `Transient`、无 `export_target`、且 `v.last_pass == exec_idx`，自动将 `StoreOp` 设为 `StoreOp::DontCare`；其余情况保持 `StoreOp::Store`（只读深度附件 `read_depth` 固定 `LoadOp::Load`，其 `StoreOp` 同样按生命周期是否终结自动优化）。
- 同步生成 `rhi::AttachmentFormats`，供 Pass 回调通过 `res.attachment_formats()` 获取并匹配 PSO。

### 5d. Epilogue Barriers（图尾出口转换）
遍历所有活跃的 `Imported` 或带 `export_target` 的资源：若声明了 `final_usage != Undefined` 且当前物理状态与之不同，则在所有 Pass 执行完之后统一发射收尾 Barrier（例如把离屏视口转为 `FragmentShaderRead` 供 ImGui 采样，或把 Swapchain 转为 `Present`）。
