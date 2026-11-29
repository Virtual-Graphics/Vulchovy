#define GLFW_INCLUDE_NONE
#include <GLFW/glfw3.h>
#include <glad/glad.h>

#include "rhi/opengl/device.h"
#include "rhi/opengl/interop.h"
#include "render/renderer.h"

#include <array>
#include <iostream>
#include <memory>
#include <stdexcept>
#include <string_view>

namespace {

void run(GLFWwindow* window, bool smoke_test) {
    glfwMakeContextCurrent(window);
    auto device = vulchovy::rhi::opengl::create_device(glfwGetProcAddress, {
        .log = [](vulchovy::rhi::LogLevel level, std::string_view message) {
            if (level >= vulchovy::rhi::LogLevel::Info) std::clog << message << '\n';
        },
    });
    vulchovy::render::Renderer renderer(*device);
    const auto mesh = renderer.create_mesh({
        .vertices_ = {
            { { -0.75f, -0.6f, 0.0f }, { 0.0f, 0.0f, 1.0f } },
            { {  0.75f, -0.6f, 0.0f }, { 0.0f, 0.0f, 1.0f } },
            { {  0.0f,   0.7f, 0.0f }, { 0.0f, 0.0f, 1.0f } },
        },
        .indices_ = { 0, 1, 2 },
    });
    const auto material = renderer.create_material({ .diffuse_ = { 1.0f, 0.4f, 0.1f } });
    vulchovy::render::RenderData data;
    data.environment_.ambient_color_ = { 0.8f, 0.8f, 0.8f };
    data.environment_.clear_color_ = { 0.0f, 0.0f, 0.0f, 1.0f };
    data.items_.push_back({ .mesh_ = mesh, .material_ = material });

    if (smoke_test) {
        auto target = device->create_render_target({ .width = 64, .height = 64 });
        renderer.render(data, target.get());
        vulchovy::rhi::opengl::bind_render_target(*target);
        std::array<unsigned char, 4> center{};
        std::array<unsigned char, 4> background{};
        glReadPixels(32, 32, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, center.data());
        glReadPixels(0, 0, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, background.data());
        if (glGetError() != GL_NO_ERROR || center[0] < 100 || center[0] <= center[1] || background[0] != 0) {
            throw std::runtime_error("Offscreen triangle did not produce the expected pixels");
        }
        return;
    }

    while (!glfwWindowShouldClose(window)) {
        glfwPollEvents();
        int width = 0, height = 0;
        glfwGetFramebufferSize(window, &width, &height);
        if (width <= 0 || height <= 0) continue;
        vulchovy::rhi::opengl::bind_default_framebuffer(width, height);
        renderer.render(data);
        glfwSwapBuffers(window);
    }
}

} // namespace

int main(int argc, char** argv) {
    const bool smoke_test = argc == 2 && std::string_view(argv[1]) == "--smoke-test";
    if (!glfwInit()) {
        std::cerr << "GLFW initialization failed\n";
        return 1;
    }
    const auto result = [&] {
        glfwWindowHint(GLFW_CONTEXT_VERSION_MAJOR, 4);
        glfwWindowHint(GLFW_CONTEXT_VERSION_MINOR, 6);
        glfwWindowHint(GLFW_OPENGL_PROFILE, GLFW_OPENGL_CORE_PROFILE);
        glfwWindowHint(GLFW_VISIBLE, smoke_test ? GLFW_FALSE : GLFW_TRUE);
        std::unique_ptr<GLFWwindow, decltype(&glfwDestroyWindow)> window(
                glfwCreateWindow(800, 600, "Vulchovy", nullptr, nullptr), glfwDestroyWindow);
        if (!window) {
            std::cerr << "Could not create an OpenGL 4.6 Core window\n";
            return 1;
        }
        try {
            run(window.get(), smoke_test);
            return 0;
        } catch (const std::exception& error) {
            std::cerr << error.what() << '\n';
            return 1;
        }
    }();
    glfwTerminate();
    return result;
}
