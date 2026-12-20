#pragma once

#include "course/GameState.h"

#include <glm/vec2.hpp>
#include <glm/vec3.hpp>
#include <nlohmann/json.hpp>

#include <cstdint>
#include <set>
#include <string>
#include <vector>

namespace eng
{
    class Scene;
}

namespace game
{
    class CourseDirector;
    struct ShotOutcome;

    // Aim analytics for one run, built from the simulation's own shot events
    // (so a verifier that re-simulates a run recomputes the exact same report):
    //  - reaction: time from GO to the first round of each drill
    //  - time between kills
    //  - miss error: angle between a missed round and the nearest live target
    //  - grouping: where hits land relative to target centres (bias + spread),
    //    in the shooter's view plane, i.e. "you shoot 4 cm low and 2 cm left"
    class AimTracker
    {
    public:
        AimTracker(eng::Scene* scene, CourseDirector* director);

        void Update();                 // once per tick, after the director
        nlohmann::json Report() const; // stored in the run file
        std::string Summary() const;   // one line for logs

        // Pure helpers (unit-tested).
        static float AngleToPointDegrees(const glm::vec3& origin, const glm::vec3& direction,
                                         const glm::vec3& point);
        // Hit offset from the target centre in the plane facing the shooter:
        // x = right (+) / left (-), y = up (+) / down (-), metres.
        static glm::vec2 ViewPlaneOffset(const glm::vec3& direction, const glm::vec3& centre,
                                         const glm::vec3& hitPoint);

    private:
        void OnShot(const ShotOutcome& shot);

        eng::Scene* m_scene = nullptr;
        CourseDirector* m_director = nullptr;
        GameState m_lastState = GameState::MainMenu;
        double m_drillStartTime = 0.0;
        double m_lastKillTime = 0.0;
        bool m_awaitingFirstShot = false;

        int m_shots = 0;
        int m_hits = 0;
        std::vector<double> m_reactions;
        std::vector<double> m_killIntervals;
        std::vector<float> m_missErrors;
        std::vector<glm::vec2> m_hitOffsets;
        std::set<std::uint64_t> m_killed;
    };
}
