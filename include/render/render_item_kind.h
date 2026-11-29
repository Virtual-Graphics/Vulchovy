#pragma once
#include <cstdint>

namespace vulchovy::render {

enum class RenderItemKind : std::uint8_t {
    Mesh,
    Sprite,
};

} // namespace vulchovy::render
