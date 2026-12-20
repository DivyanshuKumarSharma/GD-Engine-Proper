#pragma once

#include <glm/geometric.hpp>
#include <glm/trigonometric.hpp>
#include <glm/vec3.hpp>

#include <algorithm>
#include <cmath>

// Small, dependency-free aiming geometry shared by the live aim tracker and
// the drill difficulty analyzer.
namespace game::aim
{
    // Angle (degrees) between a view direction and the direction to a point.
    inline float AngleToPointDegrees(const glm::vec3& origin, const glm::vec3& direction, const glm::vec3& point)
    {
        const glm::vec3 to = point - origin;
        const float len = glm::length(to);
        const float dirLen = glm::length(direction);
        if (len < 1e-6f || dirLen < 1e-6f)
        {
            return 0.0f;
        }
        const float c = std::clamp(glm::dot(to / len, direction / dirLen), -1.0f, 1.0f);
        return glm::degrees(std::acos(c));
    }

    // Full angular width (degrees) of something `width` metres across seen
    // from `distance` metres.
    inline double AngularWidthDegrees(double width, double distance)
    {
        if (distance <= 1e-6)
        {
            return 180.0;
        }
        return glm::degrees(2.0 * std::atan(0.5 * width / distance));
    }

    // Fitts' index of difficulty (Shannon form), bits.
    inline double FittsIndexOfDifficulty(double distanceDegrees, double widthDegrees)
    {
        return std::log2(std::max(distanceDegrees, 0.0) / std::max(widthDegrees, 1e-3) + 1.0);
    }

    // Probability that a shot lands inside a disc of `radiusDegrees` when the
    // aim error is an isotropic 2-D Gaussian with `sigmaDegrees` per axis
    // (Rayleigh-distributed miss distance).
    inline double HitProbability(double radiusDegrees, double sigmaDegrees)
    {
        if (sigmaDegrees <= 1e-9)
        {
            return radiusDegrees > 0.0 ? 1.0 : 0.0;
        }
        const double r = radiusDegrees / sigmaDegrees;
        return 1.0 - std::exp(-0.5 * r * r);
    }
}
