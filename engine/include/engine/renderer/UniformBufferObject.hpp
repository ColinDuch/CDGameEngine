#pragma once

#include <glm/glm.hpp>

// un lampe, telle que le GPU le rçoit
struct GpuLight {
    glm::vec4 positionRange{0.0f};          // xyz = sa place in world et w = sa portée 
    glm::vec4 colorIntensity{0.0f};         // rgb pour les couleurs et w pour l'inensité 
};

// le max de lampes calculé par img même que les shaders
// mais tu peux en foutre autant que tu veux juste on calcule les 32 "premières" que la cam voit pour l'opti
constexpr int MAX_LIGHTS = 32;

struct UniformBufferObject {
    alignas(16) glm::mat4 view;
    alignas(16) glm::mat4 proj;

    alignas(16) glm::vec3 lightDirection;
    alignas(16) glm::vec3 lightColor;
    alignas(4)  float lightIntensity;
    alignas(4)  float ambientStrength;
    alignas(16) glm::vec3 cameraPosition;
    alignas(4)  float shininess;
    float exposure = 1.0f;
    alignas(16) glm::mat4 lightSpace{1.0f};
    float shadowStrength = 0.6f;
    int lightCount = 0;         // cmb de sources de lumières sont remplies dans lights
    alignas(16) GpuLight lights[MAX_LIGHTS];
};