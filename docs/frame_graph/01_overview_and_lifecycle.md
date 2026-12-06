# 01. 总览与帧生命周期

## 1. 为什么引入 Frame Graph

在传统手动管线中，渲染器容易积累三类耦合问题：
1. **跨 Pass 数据硬编码**：`ShadowPass` 产出的阴影图和矩阵需要硬编码在共享上下文结构体中。
2. **中间资源手工管理**：每个 Pass 自己维护 `RenderTarget`，手动处理 `resize()`，无法跨 Pass 复用显存。
3. **同步与状态易错（尤其是迁移到 Vulkan 后）**：手动维护 `VkImageLayout`、Pipeline Barrier、`ImageUsage` 标志以及 `LoadOp` / `StoreOp` 极易出现竞态或裁剪遗漏。

`vulchovy::render::fg` 将渲染管线拆分为**声明（Setup）— 编译（Compile）— 执行（Execute）**三个阶段：Pass 只需声明“我要创建/读/写哪些资源”，依赖排序、无用 Pass 裁剪、显存池化复用、Barrier 合成和 `begin_rendering()` / `end_rendering()` 均由 Frame Graph 自动完成。

---

## 2. 模块文件分布

### 公开接口（`include/render/`）
上层应用（如 `vulcal_editor`）与内置 Pass 均只依赖公开头文件：

| 文件 | 职责 |
|---|---|
| `frame_graph/types.h` | 强类型句柄 `ImageHandle` / `BufferHandle`、`ImageDesc` / `BufferDesc`、`PersistentImage`、`PassType`、`BackbufferHandles` |
| `frame_graph/linear_arena.h` | 每帧重置的线性内存分配器 `LinearArena` |
| `frame_graph/blackboard.h` | 强类型 O(1) 跨 Pass 数据黑板 `Blackboard` |
| `frame_graph/builder.h` | Setup 阶段声明接口 `Builder` 与 `GraphicsBuilder` |
| `frame_graph/resources.h` | Execute 阶段安全资源解析器 `Resources` |
| `frame_graph/transient_pool.h` | 跨帧瞬态资源池与 `ImageView` 缓存 `TransientPool` |
| `frame_graph/frame_graph.h` | 主入口 `FrameGraph` |
| `render_context.h` | 帧级录制上下文 `RenderContext`（命令缓冲、`push_uniform`、`defer_release`） |
| `render_blackboard.h` | 内置管线共享黑板契约 `MainTargetData`、`ShadowData` 及导入辅助函数 |

### 私有实现（`src/render/frame_graph/`）
- `frame_graph_internal.h`：图内部节点结构（`VirtualImage`、`VirtualBuffer`、`SubresourceTracker`、`PassNode`、`FrameGraph::Impl`）
- `frame_graph.cpp`：生命周期、`import_*` / `export_image`、`execute()` 与查询接口
- `builder.cpp`：`Builder` / `GraphicsBuilder` 与 Per-Subresource 依赖建边
- `compiler.cpp`：5 阶段编译流水线
- `resources.cpp`：`Resources` 权限校验与 `ImageView` 解析
- `transient_pool.cpp`：资源池、TTL 淘汰与 `ImageView` 缓存
- `graphviz.cpp`：`dump_graphviz()` DOT 导出

---

## 3. 单帧完整生命周期

```text
  Renderer::begin_frame()
     │  ├─ FrameManager 轮转 slot，等待对应 Fence 并释放上一周期的 defer_release 资源
     │  └─ TransientPool::begin_frame() 按 TTL 淘汰过期池化对象
     ▼
  FrameGraph::reset() + Blackboard::clear()
     │  └─ 清空图节点并重置 LinearArena（保留底层内存块，稳态 0 次堆分配）
     ▼
  [1. Setup 阶段]
     │  ├─ 导入外部目标：import_image() / import_backbuffer()
     │  ├─ 注册 Pass：add_graphics_pass() / add_compute_pass() / add_transfer_pass() / add_custom_pass()
     │  └─ 每个 Pass 通过 Builder/GraphicsBuilder 创建瞬态资源并声明 read/write/attachment
     ▼
  [2. Compile 阶段] FrameGraph::compile()
     │  └─ 拓扑排序 -> 死 Pass 裁剪 -> 生命周期与 Usage 推导 -> 池化/Aliasing 分配 -> Barrier 与 RenderingInfo 合成
     ▼
  [3. Execute 阶段] FrameGraph::execute(RenderContext&)
     │  ├─ 按编译序遍历活跃 Pass：
     │  │     1. 若有 pre_barriers，调用 cmd.pipeline_barrier()
     │  │     2. 若为 Graphics Pass，自动调用 cmd.begin_rendering(pass.rendering_info)
     │  │     3. 执行用户回调 execute(pass_data, resources, render_context)
     │  │     4. 若为 Graphics Pass，自动调用 cmd.end_rendering()
     │  ├─ 若有 epilogue_barriers，在所有 Pass 结束后统一转换导出资源状态
     │  └─ 将带 export_image() 标记的物理图像所有权提交给外部 PersistentImage
     ▼
  Renderer::end_frame()
        └─ 结束命令缓冲录制并提交至 GPU，绑定当前帧 Fence
```

---

## 4. `RenderContext` 与 `Resources` 的职责划分

在回调 `execute(const PassData& data, const fg::Resources& res, RenderContext& ctx)` 中，两个参数职责严格正交：

- **`RenderContext`（帧级，整个 `FrameGraph::execute` 共享）**：
  - `ctx.device()`：底层 `rhi::Device`
  - `ctx.commands()`：当前帧的 `rhi::CommandBuffer`
  - `ctx.allocate_uniform(...)` / `ctx.push_uniform(...)`：从当前帧的 `UniformArena` 分配并绑定 Uniform
  - `ctx.defer_release(...)`：延迟到当前帧 Fence 完成后安全销毁 GPU 资源
- **`fg::Resources`（Pass 级，随每个 Pass 切换）**：
  - `res.image(handle)` / `res.buffer(handle)`：解析真实 RHI 资源（**带 Setup 权限校验**，未声明则抛异常）
  - `res.sampled_view(handle, range)`：获取缓存的采样 `rhi::ImageView`（自动处理深度 Aspect 与数组视图）
  - `res.attachment_formats()`：获取当前 Graphics Pass 的附件格式签名，用于 PSO 缓存查表
