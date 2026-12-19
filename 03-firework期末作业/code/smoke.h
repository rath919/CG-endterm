#pragma once

#include <glm/glm.hpp>
#include <vector>

struct SmokeInstance {
    glm::vec4 centerRadius;
    glm::vec4 tintOpacity;
    glm::vec3 angleOffset;
};

void smokeReset();
void smokeTrail(const glm::vec3& position);
void smokeBurst(const glm::vec3& position, const glm::vec3& color,
                const glm::vec3& ringNormal = glm::vec3(0.0f));
void smokeSplit(const glm::vec3& position, const glm::vec3& color);
void smokeUpdate(float dt);
const std::vector<SmokeInstance>& smokeInstances(const glm::vec3& camera);
