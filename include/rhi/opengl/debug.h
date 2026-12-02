#pragma once
#include <glad/glad.h>

#include "rhi/log.h"

namespace vulchovy::rhi::gl {

inline const char* debug_source_str(GLenum source) {
    switch (source) {
    case GL_DEBUG_SOURCE_API:             return "API";
    case GL_DEBUG_SOURCE_WINDOW_SYSTEM:   return "WindowSystem";
    case GL_DEBUG_SOURCE_SHADER_COMPILER: return "ShaderCompiler";
    case GL_DEBUG_SOURCE_THIRD_PARTY:     return "ThirdParty";
    case GL_DEBUG_SOURCE_APPLICATION:     return "Application";
    case GL_DEBUG_SOURCE_OTHER:           return "Other";
    default:                              return "Unknown";
    }
}

inline const char* debug_type_str(GLenum type) {
    switch (type) {
    case GL_DEBUG_TYPE_ERROR:               return "Error";
    case GL_DEBUG_TYPE_DEPRECATED_BEHAVIOR: return "DeprecatedBehavior";
    case GL_DEBUG_TYPE_UNDEFINED_BEHAVIOR:  return "UndefinedBehavior";
    case GL_DEBUG_TYPE_PORTABILITY:         return "Portability";
    case GL_DEBUG_TYPE_PERFORMANCE:         return "Performance";
    case GL_DEBUG_TYPE_MARKER:              return "Marker";
    case GL_DEBUG_TYPE_PUSH_GROUP:          return "PushGroup";
    case GL_DEBUG_TYPE_POP_GROUP:           return "PopGroup";
    case GL_DEBUG_TYPE_OTHER:               return "Other";
    default:                                return "Unknown";
    }
}

inline void GLAPIENTRY debug_message_callback(GLenum source, GLenum type, GLuint id,
        GLenum severity, GLsizei /*length*/, const GLchar* message, const void* user_param) noexcept {
    detail::LogScope log_scope(static_cast<const LogSink*>(user_param));
    const char* src = debug_source_str(source);
    const char* typ = debug_type_str(type);

    switch (severity) {
    case GL_DEBUG_SEVERITY_HIGH:
        ::vulchovy::rhi::detail::log(::vulchovy::rhi::LogLevel::Error, "[GL] {} | {} | id={} | {}", src, typ, id, message);
        break;
    case GL_DEBUG_SEVERITY_MEDIUM:
        ::vulchovy::rhi::detail::log(::vulchovy::rhi::LogLevel::Warning, "[GL] {} | {} | id={} | {}", src, typ, id, message);
        break;
    case GL_DEBUG_SEVERITY_LOW:
        ::vulchovy::rhi::detail::log(::vulchovy::rhi::LogLevel::Info, "[GL] {} | {} | id={} | {}", src, typ, id, message);
        break;
    case GL_DEBUG_SEVERITY_NOTIFICATION:
        ::vulchovy::rhi::detail::log(::vulchovy::rhi::LogLevel::Debug, "[GL] {} | {} | id={} | {}", src, typ, id, message);
        break;
    default:
        ::vulchovy::rhi::detail::log(::vulchovy::rhi::LogLevel::Trace, "[GL] {} | {} | id={} | {}", src, typ, id, message);
        break;
    }
}

inline void init_debug_output(const LogSink& log) {
    glEnable(GL_DEBUG_OUTPUT);
    glEnable(GL_DEBUG_OUTPUT_SYNCHRONOUS);
    glDebugMessageCallback(debug_message_callback, &log);
    glDebugMessageControl(GL_DONT_CARE, GL_DONT_CARE, GL_DEBUG_SEVERITY_NOTIFICATION, 0, nullptr, GL_FALSE);
}

class DebugScope {
public:
    explicit DebugScope(const char* name) {
        glPushDebugGroup(GL_DEBUG_SOURCE_APPLICATION, 0, -1, name);
    }

    ~DebugScope() { glPopDebugGroup(); }

    DebugScope(const DebugScope&) = delete;
    DebugScope& operator=(const DebugScope&) = delete;
};

inline void set_object_label(GLenum identifier, GLuint id, const char* label) {
    glObjectLabel(identifier, id, -1, label);
}

} // namespace vulchovy::rhi::gl
