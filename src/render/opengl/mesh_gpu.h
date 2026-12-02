#pragma once
#include "rhi/opengl/index_buffer.h"
#include "rhi/opengl/vertex_buffer.h"
#include "rhi/opengl/vertex_array.h"
#include "render/resources/mesh_data.h"

namespace vulchovy::render{
class MeshGPU {
public:
    explicit MeshGPU(const MeshData& data){
        vertex_buffer_.set_data(data.vertices_);
        index_buffer_.set_data(data.indices_, rhi::gl::IndexBuffer::Type::Uint32);

        const rhi::gl::VertexLayout layout{
            {
              { 0, 3, GL_FLOAT, GL_FALSE, offsetof(Vertex, position) },
              { 1, 3, GL_FLOAT, GL_FALSE, offsetof(Vertex, normal)   }
            },
            sizeof(Vertex)
        };

        vertex_array_.set_vertex_buffer(vertex_buffer_, layout);
        vertex_array_.set_index_buffer(index_buffer_);
    }

    const rhi::gl::VertexArray& vertex_array() const { return vertex_array_; }
private:
    rhi::gl::VertexBuffer vertex_buffer_;
    rhi::gl::IndexBuffer index_buffer_;
    rhi::gl::VertexArray vertex_array_;
};
}