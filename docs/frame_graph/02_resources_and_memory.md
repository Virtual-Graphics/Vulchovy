# 02. 核心概念：资源、内存与对象模型

本文逐一解释 `vulchovy::render::fg` 中的所有核心数据结构及其相互关系。

---

## 1. 对外句柄与配置：`ImageHandle` / `BufferHandle` / `PersistentImage`

### `ImageHandle` 与 `BufferHandle`（`include/render/frame_graph/types.h`）
```cpp
struct ResourceHandle {
    std::uint16_t index      = kInvalidResourceIndex; // 0xFFFF
    std::uint16_t generation = 0;                     // 每次 FrameGraph::reset() 递增
};
struct ImageHandle  : ResourceHandle {};
struct BufferHandle : ResourceHandle {};
```
- **强类型**：编译期阻止把图像句柄传给需要缓冲区的接口（反之亦然）。
- **稳定 ID（非外部 SSA 版本号）**：无论同一张图被多少 Pass 读写，外部拿到的 `ImageHandle` 始终是同一个。依赖顺序与并发关系由内部 `SubresourceTracker` 按 `(mip, layer)` 精确追踪。
- **防跨帧误用**：`generation` 在每次 `FrameGraph::reset()` 后递增，把上一帧残留的句柄传给新一帧会立刻在 `require_image()` / `require_buffer()` 处报错。

### `PersistentImage`（跨帧持久图像容器）
- **作用**：用于需要在多帧之间保留数据的渲染特性（例如 **TAA History**、Motion Vector、自动曝光直方图）。
- **内部成员**：
  - `std::shared_ptr<rhi::Image> image`：真实物理图像。
  - `rhi::ResourceUsage last_usage`：该图像在上一帧结束时所处的最终状态。
- **典型用法**：
  1. 第 $N$ 帧：Pass 创建一张 Transient 图像并写入，调用 `graph.export_image(curr, history, ResourceUsage::FragmentShaderRead)`。帧末编译期不会将它退回 `TransientPool`，而是把物理图像所有权和 `final_usage` 写入 `history`。
  2. 第 $N+1$ 帧：通过 `graph.import_image("History", history)` 重新导入，图直接知道它的入口状态已经是 `FragmentShaderRead`，做到**零拷贝跨帧传递且无多余 Barrier**。

---

## 2. 内部虚拟节点：`ResourceOrigin`、`VirtualImage`、`VirtualBuffer`、`SubresourceTracker`

这些结构位于 `src/render/frame_graph/frame_graph_internal.h`，只在图编译与执行期内部使用。

### `ResourceOrigin`（资源起源分类）
```cpp
enum class ResourceOrigin : std::uint8_t {
    Transient = 0, // 由 Pass 在 Setup 阶段通过 builder.create_*() 创建的帧内临时资源
    Imported,      // 由外部通过 graph.import_image/buffer() 导入的资源（如 RenderTarget、PersistentImage）
    Backbuffer,    // 宿主窗口的默认帧缓冲（OpenGL 下对应 window_output=true；未来 Vulkan 对应 Swapchain）
};
```
`ResourceOrigin` 直接决定了编译器的三项关键行为：
1. **裁剪根判定**：写入 `Imported` 或 `Backbuffer` 的 Pass 被视为有外部输出，不会在死 Pass 裁剪阶段被移除；只写 `Transient` 且无下游读取（也未 `export_image`）的 Pass 会被裁掉。
2. **资源分配策略**：`Transient` 在 Stage 4 从 `TransientPool` 分配并在生命周期结束后归还；`Imported` 直接使用外部传入的物理资源；`Backbuffer` 没有物理 `rhi::Image` 对象。
3. **`StoreOp` 优化**：仅当附件是 `Transient`、未被 `export_image`、且当前 Pass 是它生命周期的最后一站（`last_pass == exec_idx`）时，编译器才会将其 `StoreOp` 自动优化为 `StoreOp::DontCare`。

### `VirtualImage` 与 `VirtualBuffer`
它们是 Frame Graph 在**虚拟层**对一张图像或一块缓冲区的完整描述，记录了资源从 Setup 到 Execute 的全部元数据：
- **描述符与身份**：`name`、`desc`、`origin`、`is_backbuffer_depth`
- **边界状态**：`initial_usage`、`final_usage`、`export_target`（`PersistentImage*`）
- **编译器推导结果**：
  - `inferred_usage`：汇总所有活跃 Pass 对它的读写后自动推导出的 `rhi::ImageUsage` / `rhi::BufferUsage`
  - `[first_pass, last_pass]`：在拓扑序中的活跃生命周期区间
  - `live`：是否存活（未被裁剪）
  - `aliased_in_frame`：是否在帧内复用了其他已结束生命周期资源的物理对象
- **物理绑定**：`physical_image` / `physical_buffer`（`Imported` 在导入时即绑定，`Transient` 在 Stage 4 分配时绑定）
- **依赖追踪器**：`VirtualImage` 拥有扁平数组 `std::vector<SubresourceTracker> subresources`（索引为 `layer * mip_levels + mip`）；`VirtualBuffer` 拥有单个 `SubresourceTracker tracker`。

### `SubresourceTracker`（Per-Subresource 依赖时间线）
```cpp
struct SubresourceTracker {
    std::uint32_t              last_writer = kInvalidPass;
    std::vector<std::uint32_t> active_readers;
};
```
这是实现 **CSM 级联阴影** 和 **Bloom Mip 链** 无 Bug 的核心：
- 对某个 `(mip, layer)` 的每次声明：
  - **如果是读（`read` / `read_depth`）**：向 `last_writer` 建立 **RAW（Read-After-Write）** 依赖边，并把当前 Pass 加入 `active_readers`。
  - **如果是写（`write` / `write_color` / `write_depth`）**：向 `last_writer` 建立 **WAW** 边，向所有 `active_readers` 建立 **WAR** 边，随后将 `last_writer` 更新为当前 Pass 并清空 `active_readers`。
- 因为每个 `(mip, layer)` 都有自己独立的 `SubresourceTracker`：
  - 写 `layer 0..3` 的 4 个 Cascade Pass 互相独立、无假依赖；之后读全部 4 层的 `ForwardPass` 会同时把 4 个 `last_writer` 连成前驱，**绝不误裁剪**。
  - Bloom Pass $i$ 读 `mip i-1`、写 `mip i` 落在不同的 tracker 上，**不产生自环**。

---

## 3. 内存与池化：`LinearArena` 与 `TransientPool`

### `LinearArena`（帧内线性分配器，`include/render/frame_graph/linear_arena.h`）
Frame Graph 每帧重建（Immediate-mode graph）。如果每帧为每个 `PassData`、Execute Lambda 闭包和 `Blackboard` 条目调用 `std::make_unique` / `new`，会产生大量碎片化堆分配。
- `LinearArena` 维护若干块固定大小（默认 64KB）的连续内存块。
- `create<T>(args...)` 直接在当前块上做对齐指针 Bump 分配并 `std::construct_at`，若 `T` 非平凡析构，则把析构回调压入单向链表。
- 帧末 `reset()` 时按 LIFO 逆序调用所有析构回调，并将各内存块的 `offset` 归零，**底层内存块本身保留给下一帧复用**，使稳态渲染达到 **0 次堆分配**。

### `TransientPool`（跨帧瞬态资源池 & View 缓存，`include/render/frame_graph/transient_pool.h`）
`TransientPool` 挂在 `Renderer::Impl` 上跨帧存活，承担两项核心职责：

1. **物理资源池化与帧内/跨帧复用**：
   - `acquire_image(desc)` / `acquire_buffer(desc)`：忽略 `debug_name`，按规范化后的完整描述符匹配空闲池。命中则直接复用，未命中才调用 `device_.create_image()` / `create_buffer()`。
   - `release_image(img)` / `release_buffer(buf)`：在 Stage 4 编译模拟时，当一个资源到达 `last_pass` 且没有设置 `export_target`，立即退回池中并记录当前帧号 `last_used_frame`。**同一帧后续 Pass 申请同规格资源时可直接复用它（帧内 Object-level Aliasing）**。
   - `begin_frame(frame_index, defer_release)`：每帧开始时检查池中对象，若 `frame_index - last_used_frame > unused_ttl_frames`（例如窗口 Resize 后旧尺寸 RT 不再使用），则从池中淘汰，并通过 `Frame::defer_release()` 交给当前帧，保证 GPU 上仍在使用的 in-flight 资源不会被提前销毁。

2. **`ImageView` 缓存**：
   - `get_or_create_view(image, view_desc)`：以 `(const rhi::Image*, 规范化 ImageViewDesc)` 为键缓存 `std::shared_ptr<rhi::ImageView>`，避免每帧重复创建 `VkImageView` 或 OpenGL TextureView。
   - 随所属 `rhi::Image` 过期一并清理，也可通过 `forget_views(image)` 手动摘除。

---

## 4. 执行期访问器：`Resources`（`include/render/frame_graph/resources.h`）

`Resources` 是传给 Pass Execute 回调的只读代理对象，绑定了当前正在执行的 `pass_index`：
- **权限强校验**：调用 `res.image(h)` / `res.sampled_view(h)` / `res.buffer(h)` 时，会检查该 Pass 在 Setup 阶段是否真的声明过对 `h` 的读/写访问；未声明即访问直接抛出 `std::logic_error`，把 Vulkan 下最难排查的漏写依赖问题拦截在 CPU 端。
- **视图自动匹配**：`res.sampled_view(h, range)` 会自动根据格式选择 `ImageAspect::Depth`（规避 Vulkan 禁止采样 `DepthStencil` 复合 Aspect 的限制），并根据 `array_layer_count > 1` 自动选择 `ImageViewType::D2Array`。
- **格式签名**：`res.attachment_formats()` 返回当前 Graphics Pass 的 `rhi::AttachmentFormats`（所有颜色附件格式、深度格式与采样数），供 Pass 内部懒加载/查表匹配正确的 `GraphicsPipeline`。
