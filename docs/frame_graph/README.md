# `vulchovy::render::fg` 文档导航

本目录系统介绍 `vulchovy` 渲染器的 Frame Graph 子系统（`vulchovy::render::fg`）。该模块采用 **Vulkan-first** 设计，在保持当前 OpenGL 后端无缝运行的同时，原生支持 Subresource 级依赖追踪、自动 Barrier 合成、死 Pass 裁剪、帧内瞬态资源复用以及跨帧资源持久化。

## 文档目录

1. [01. 总览与帧生命周期](01_overview_and_lifecycle.md)
   - Frame Graph 解决什么问题
   - 公开接口分层（`FrameGraph`、`Builder` / `GraphicsBuilder`、`Blackboard`、`Resources`、`RenderContext`）
   - 单帧完整生命周期：`Setup → Compile → Execute → Reset`

2. [02. 核心概念：资源、内存与对象模型](02_resources_and_memory.md)
   - 句柄与起源：`ImageHandle` / `BufferHandle`、`ResourceOrigin`
   - 内部图节点：`VirtualImage`、`VirtualBuffer`、`SubresourceTracker`
   - 生命周期与池化：`TransientPool`、`PersistentImage`、`LinearArena`
   - 执行期访问器：`Resources`

3. [03. 五阶段编译器原理](03_compiler_pipeline.md)
   - Stage 1：基于 Per-Subresource DAG 的稳定 Kahn 拓扑排序与环检测
   - Stage 2：反向死 Pass 与死资源裁剪
   - Stage 3：生命周期区间分析与 `ImageUsage` / `BufferUsage` 自动推导
   - Stage 4：帧内对象级 Aliasing 与跨帧池化分配
   - Stage 5：Subresource Barrier 合并、`RenderingInfo` 构建与 `StoreOp::DontCare` 优化

4. [04. 实战模式与调试指南](04_practical_patterns.md)
   - 编写标准 Graphics Pass（`ShadowPass` / `ForwardPass` / `SpritePass` 范式）
   - CSM 级联阴影数组（`subresource_layer`）
   - Bloom 同图 Mip 链（`subresource_mip`）
   - TAA 跨帧零拷贝历史缓冲（`export_image` + `PersistentImage`）
   - 上层应用扩展（`Renderer::execute_graph` 与 `RenderHooks`）
   - 使用 `dump_graphviz()` 可视化调试
