#pragma once
#include <glm/glm.hpp>
namespace vulchovy::render {

struct Material {
    glm::vec3 albedo_{ 0.9f };
    float     metallic_  = 0.0f;
    float     roughness_ = 0.5f;
    float     ao_        = 1.0f;
    glm::vec3 emissive_{ 0.0f };
};

}
