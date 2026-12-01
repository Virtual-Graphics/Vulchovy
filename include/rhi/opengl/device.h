#pragma once

#include "rhi/device.h"

#include <memory>

namespace vulchovy::rhi::opengl {

using ProcAddress = void (*)();
using ProcLoader = ProcAddress (*)(const char*);

// Keep the host's OpenGL 4.6 Core context current while using or destroying the device and its resources.
// The current backend supports one active device per process.
std::unique_ptr<Device> create_device(ProcLoader load_proc, DeviceOptions options = {});

} // namespace vulchovy::rhi::opengl
