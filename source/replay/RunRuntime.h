#pragma once

#include "replay/RunFile.h"

#include <glm/vec3.hpp>
#include <nlohmann/json.hpp>

#include <cstdint>
#include <random>
#include <string>
#include <vector>

class Player;

namespace eng
{
    class Scene;
}

namespace game
{
    class CourseDirector;
    class CourseProject;
}

// The pieces of run recording/verification that touch live game objects.
namespace game::replay
{
    // Identifies the exact course a run was played on: the playable scene
    // after movement/loadout are applied, every drill (targets, paths,
    // objectives, par times) and the player tuning file, plus the simulation
    // version. Editing anything that could change an outcome changes it.
    std::string CourseFingerprint(const nlohmann::json& playableScene,
                                  const CourseProject& project,
                                  const std::string& playerConfigText);

    // Hash of everything that decides the rest of the run: course state and
    // timers, stats, the player's transform/aim/weapon, and every drill object.
    std::uint64_t HashSimulationState(std::uint64_t tick, const CourseDirector& director,
                                      const Player& player, eng::Scene& scene);

    // What the director says happened, in claim form.
    RunClaims ClaimsFromDirector(const CourseDirector& director, std::uint64_t endTick);

    // Plays a course purely through input: it only ever produces the action
    // frame a person could produce (look deltas in whole pixels, button
    // presses), never touching game state. Used to record reproducible runs
    // for the verification tests. It reads the world to decide where to look
    // - exactly what the person at the keyboard does.
    class InputBot
    {
    public:
        explicit InputBot(std::uint32_t seed) : m_rng(seed) {}

        ActionFrame Next(const std::vector<std::string>& actions, const CourseDirector& director,
                         Player& player, eng::Scene& scene);

    private:
        std::mt19937 m_rng;
        int m_fireCooldownTicks = 0;
        bool m_fireDownLastTick = false;
        std::uint32_t m_lastDown = 0;

        // Walking: a sticky side to go around obstacles, and stuck detection.
        int m_avoidSide = 0;            // +1 left, -1 right, 0 undecided
        glm::vec3 m_lastPosition = glm::vec3(0.0f);
        int m_stuckTicks = 0;
        int m_jumpTicks = 0;
    };
}
