cmake_minimum_required(VERSION 3.28)
project(Vulchovy LANGUAGES C CXX)

option(VULCHOVY_BUILD_GLFW_EXAMPLE "Build the standalone GLFW example" OFF)

if(NOT TARGET glm::glm)
    include(FetchContent)
    FetchContent_Declare(glm
        GIT_REPOSITORY https://github.com/g-truc/glm.git
        GIT_TAG 1.0.3
        GIT_SHALLOW TRUE
    )
    FetchContent_MakeAvailable(glm)
endif()
add_subdirectory(third_party/glad)

foreach(shader IN ITEMS gbuffer.vert gbuffer.frag deferred_lighting.frag transparent.vert transparent.frag shadow.vert shadow.frag sprite.vert sprite.frag ui.vert ui.frag pick_mesh.vert pick_mesh.frag pick_sprite.vert pick_sprite.frag debug_line.vert debug_line.frag editor_grid.vert editor_grid.frag skybox.vert skybox.frag fullscreen.vert bloom_prefilter.frag bloom_downsample.frag bloom_upsample.frag tone_mapping.frag fxaa.frag taa.frag gtao.frag gtao_denoise.frag cas.frag ibl_brdf_lut.comp ibl_equirect_to_cube.comp ibl_irradiance.comp ibl_prefilter.comp)
    set(shader_path "${CMAKE_CURRENT_SOURCE_DIR}/src/render/shaders/${shader}")
    set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${shader_path}")
    string(MAKE_C_IDENTIFIER "${shader}" shader_identifier)
    string(TOUPPER "${shader_identifier}" shader_variable)
    file(READ "${shader_path}" "${shader_variable}")
endforeach()

set(embedded_shaders_dir "${CMAKE_CURRENT_BINARY_DIR}/generated")
configure_file(
    src/render/shaders/embedded_shaders.h.in
    "${embedded_shaders_dir}/render/shaders/embedded_shaders.h"
    @ONLY NEWLINE_STYLE LF
)

add_library(vulchovy STATIC
    src/rhi/device.cpp
    src/rhi/log.cpp
    src/rhi/opengl/command_buffer.cpp
    src/rhi/opengl/device_buffer.cpp
    src/rhi/opengl/fence.cpp
    src/rhi/opengl/frame_buffer.cpp
    src/rhi/opengl/image.cpp
    src/rhi/opengl/image_view.cpp
    src/rhi/opengl/device.cpp
    src/rhi/opengl/pipeline.cpp
    src/rhi/opengl/pipeline_state.cpp
    src/rhi/opengl/sampler.cpp
    src/render/camera.cpp
    src/render/culling.cpp
    src/render/debug_draw.cpp
    src/render/ibl_baker.cpp
    src/render/frame/frame_manager.cpp
    src/render/frame/uniform_arena.cpp
    src/render/frame_graph/builder.cpp
    src/render/frame_graph/compiler.cpp
    src/render/frame_graph/frame_graph.cpp
    src/render/frame_graph/resources.cpp
    src/render/frame_graph/transient_pool.cpp
    src/render/render_context.cpp
    src/render/render_target.cpp
    src/render/renderer.cpp
    src/render/resources/mesh_gpu.cpp
    src/render/resources/resource_manager.cpp
    src/render/resources/texture.cpp
    src/render/passes/bloom_pass.cpp
    src/render/passes/cas_pass.cpp
    src/render/passes/debug_pass.cpp
    src/render/passes/deferred_lighting_pass.cpp
    src/render/passes/fxaa_pass.cpp
    src/render/passes/gbuffer_pass.cpp
    src/render/passes/grid_pass.cpp
    src/render/passes/gtao_pass.cpp
    src/render/passes/pass.cpp
    src/render/passes/pick_pass.cpp
    src/render/passes/shadow_pass.cpp
    src/render/passes/skybox_pass.cpp
    src/render/passes/sprite_pass.cpp
    src/render/passes/taa_pass.cpp
    src/render/passes/tone_mapping_pass.cpp
    src/render/passes/transparent_pass.cpp
    src/render/passes/ui_pass.cpp
)
add_library(vulchovy::render ALIAS vulchovy)
target_compile_features(vulchovy PUBLIC cxx_std_23)
target_include_directories(vulchovy PUBLIC include PRIVATE src "${embedded_shaders_dir}")
target_link_libraries(vulchovy PUBLIC glm::glm PRIVATE vulchovy_glad)

if(VULCHOVY_BUILD_GLFW_EXAMPLE)
    add_subdirectory(examples/glfw)
endif()
