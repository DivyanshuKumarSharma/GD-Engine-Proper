#include "replay/RunRuntime.h"

#include "Player.h"
#include "course/CourseDirector.h"
#include "project/CourseProject.h"
#include "targets/KnockTargetComponent.h"
#include "targets/ReachZoneComponent.h"
#include "targets/TargetComponent.h"

#include <eng.h>

#include <glm/gtc/quaternion.hpp>

#include <algorithm>
#include <cmath>

namespace game::replay
{
    namespace
    {
        void HashObjectTree(StateHasher& h, eng::GameObject* object)
        {
            if (!object)
            {
                return;
            }
            h.Str(object->GetName());
            h.U64(object->IsAlive() ? 1u : 0u);
            const glm::vec3 p = object->GetWorldPosition();
            h.F32(p.x); h.F32(p.y); h.F32(p.z);
            if (auto* target = object->GetComponent<TargetComponent>())
            {
                h.U64(target->IsConsumed() ? 1u : 0u);
                h.F32(target->Health());
            }
            if (auto* knock = object->GetComponent<KnockTargetComponent>())
            {
                h.U64(knock->HasFired() ? 1u : 0u);
            }
            if (auto* zone = object->GetComponent<ReachZoneComponent>())
            {
                h.U64(zone->HasFired() ? 1u : 0u);
            }
            for (const auto& child : object->GetChildren())
            {
                HashObjectTree(h, child.get());
            }
        }

        float WrapDegrees(float degrees)
        {
            degrees = std::fmod(degrees + 180.0f, 360.0f);
            if (degrees < 0.0f) degrees += 360.0f;
            return degrees - 180.0f;
        }

        int Bit(const std::vector<std::string>& actions, const std::string& name)
        {
            const auto it = std::find(actions.begin(), actions.end(), name);
            return it == actions.end() ? -1 : static_cast<int>(it - actions.begin());
        }

        void CollectTargets(eng::GameObject* object, std::vector<eng::GameObject*>& shootable,
                            std::vector<eng::GameObject*>& zones)
        {
            if (!object || !object->IsAlive())
            {
                return;
            }
            if (auto* target = object->GetComponent<TargetComponent>(); target && !target->IsConsumed())
            {
                shootable.push_back(object);
            }
            else if (auto* knock = object->GetComponent<KnockTargetComponent>(); knock && !knock->HasFired())
            {
                shootable.push_back(object);
            }
            if (auto* zone = object->GetComponent<ReachZoneComponent>(); zone && !zone->HasFired())
            {
                zones.push_back(object);
            }
            for (const auto& child : object->GetChildren())
            {
                CollectTargets(child.get(), shootable, zones);
            }
        }
    }

    std::string CourseFingerprint(const nlohmann::json& playableScene, const CourseProject& project,
                                  const std::string& playerConfigText)
    {
        StateHasher h;
        h.U64(kSimulationVersion);
        h.Str(playableScene.dump());
        h.U64(project.drills.size());
        for (const auto& drill : project.drills)
        {
            h.Str(drill.ToJson().dump());
        }
        std::string normalizedConfig = playerConfigText;
        try
        {
            if (!playerConfigText.empty())
            {
                normalizedConfig = nlohmann::json::parse(playerConfigText).dump();
            }
        }
        catch (const std::exception&)
        {
            // keep the raw text; a malformed config is still part of the course
        }
        h.Str(normalizedConfig);
        return HashToHex(h.Value());
    }

    std::uint64_t HashSimulationState(std::uint64_t tick, const CourseDirector& director,
                                      const Player& player, eng::Scene& scene)
    {
        StateHasher h;
        h.U64(tick);
        h.I32(static_cast<int>(director.State()));
        h.U64(director.CurrentDrillIndex());
        h.I32(director.Stats().shotsFired);
        h.I32(director.Stats().hits);
        h.F64(director.DrillTimeSeconds());
        h.F64(director.RunTimeSeconds());
        h.I32(director.CountdownNumber());

        const glm::vec3 p = player.GetWorldPosition();
        h.F32(p.x); h.F32(p.y); h.F32(p.z);
        const glm::quat q = player.GetRotation();
        h.F32(q.w); h.F32(q.x); h.F32(q.y); h.F32(q.z);
        if (const auto* inventory = player.Inventory())
        {
            h.U64(inventory->ActiveIndex());
            h.I32(inventory->AmmoInMagazine());
            h.U64(inventory->IsReloading() ? 1u : 0u);
        }

        HashObjectTree(h, scene.FindObjectByName("DrillRoot"));
        return h.Value();
    }

    RunClaims ClaimsFromDirector(const CourseDirector& director, std::uint64_t endTick)
    {
        RunClaims c;
        c.completed = director.State() == GameState::RunComplete;
        c.endTick = endTick;
        c.finalState = ToString(director.State());
        c.drillIndex = static_cast<int>(director.CurrentDrillIndex());
        c.runTimeSeconds = director.RunTimeSeconds();
        c.shotsFired = director.Stats().shotsFired;
        c.hits = director.Stats().hits;
        if (c.completed)
        {
            const auto& score = director.FinalScore();
            c.score = score.total;
            c.objectiveScore = score.objectiveScore;
            c.accuracyBonus = score.accuracyBonus;
            c.timeBonus = score.timeBonus;
        }
        for (const auto& r : director.DrillResults())
        {
            DrillClaim d;
            d.id = r.drillId;
            d.timeSeconds = r.timeSeconds;
            d.shotsFired = r.shotsFired;
            d.hits = r.hits;
            d.objectivesCompleted = r.objectivesCompleted;
            d.totalObjectives = r.totalObjectives;
            d.score = r.score;
            c.drills.push_back(d);
        }
        return c;
    }

    namespace
    {
        bool IsSelfOrAncestor(const eng::GameObject* object, eng::GameObject* candidate)
        {
            for (eng::GameObject* o = candidate; o; o = o->GetParent())
            {
                if (o == object) return true;
            }
            return false;
        }

        // Can a shot from `eye` reach `object`? A hit on the object itself (or
        // one of its children), on the shooter, or nothing before it all count.
        bool HasLineOfSight(const glm::vec3& eye, eng::GameObject* object, const eng::GameObject* self)
        {
            const glm::vec3 target = object->GetWorldPosition();
            const float distance = glm::length(target - eye);
            if (distance < 1e-3f)
            {
                return true;
            }
            const eng::RaycastHit hit = eng::Engine::GetInstance().GetPhysicsManager().Raycast(eye, target);
            return !hit.hasHit || hit.object == self || IsSelfOrAncestor(object, hit.object) ||
                   hit.distance >= distance - 0.05f;
        }

        // Is walking `probe` metres along a flat heading clear at chest and knee height?
        bool HeadingIsClear(const glm::vec3& eye, float yawDegrees, float probe, const eng::GameObject* goal,
                            const eng::GameObject* self)
        {
            const float r = glm::radians(yawDegrees);
            const glm::vec3 dir(-std::sin(r), 0.0f, -std::cos(r));
            for (const float drop : { 0.0f, 0.9f })
            {
                const glm::vec3 from = eye - glm::vec3(0.0f, drop, 0.0f);
                const eng::RaycastHit hit = eng::Engine::GetInstance().GetPhysicsManager().Raycast(from, from + dir * probe);
                if (hit.hasHit && hit.object && hit.object != self && !IsSelfOrAncestor(goal, hit.object) &&
                    !hit.object->GetComponent<ReachZoneComponent>())
                {
                    return false;
                }
            }
            return true;
        }
    }

    ActionFrame InputBot::Next(const std::vector<std::string>& actions, const CourseDirector& director,
                               Player& player, eng::Scene& scene)
    {
        ActionFrame frame;
        const int fireBit = Bit(actions, "Fire");
        const int forwardBit = Bit(actions, "MoveForward");
        const int jumpBit = Bit(actions, "Jump");
        auto* controller = player.GetComponent<eng::PlayerControllerComponent>();
        const GameState state = director.State();

        std::uint32_t down = 0;
        if (controller && (state == GameState::Playing || state == GameState::Countdown))
        {
            std::vector<eng::GameObject*> shootable;
            std::vector<eng::GameObject*> zones;
            CollectTargets(scene.FindObjectByName("DrillRoot"), shootable, zones);

            const glm::vec3 eye = player.GetWorldPosition();
            const float yaw = controller->GetYawDegrees();
            const float pitch = controller->GetPitchDegrees();

            auto aimAngles = [&](const glm::vec3& point, float& outYaw, float& outPitch)
            {
                const glm::vec3 d = point - eye;
                outYaw = glm::degrees(std::atan2(-d.x, -d.z));
                outPitch = glm::degrees(std::atan2(d.y, std::sqrt(d.x * d.x + d.z * d.z)));
            };

            // 1) The visible target needing the least aim movement.
            eng::GameObject* goal = nullptr;
            float bestError = 1e9f;
            float goalYaw = 0.0f, goalPitch = 0.0f;
            for (auto* object : shootable)
            {
                if (!HasLineOfSight(eye, object, &player)) continue;
                float ty = 0.0f, tp = 0.0f;
                aimAngles(object->GetWorldPosition(), ty, tp);
                const float error = std::hypot(WrapDegrees(ty - yaw), tp - pitch);
                if (error < bestError)
                {
                    bestError = error;
                    goal = object;
                    goalYaw = ty;
                    goalPitch = tp;
                }
            }

            // 2) Nothing in sight: walk toward the closest hidden target, then
            //    to the finish once every target is down.
            bool walking = false;
            if (!goal)
            {
                float bestDistance = 1e9f;
                for (auto* object : shootable)
                {
                    const float d = glm::length(object->GetWorldPosition() - eye);
                    if (d < bestDistance) { bestDistance = d; goal = object; }
                }
                if (!goal && !zones.empty())
                {
                    goal = zones.front();
                }
                if (goal)
                {
                    walking = true;
                    float bearing = 0.0f, unused = 0.0f;
                    aimAngles(goal->GetWorldPosition(), bearing, unused);
                    goalPitch = 0.0f;
                    goalYaw = bearing;
                    // Steer: the free heading closest to the bearing, preferring
                    // the side already chosen so the bot commits to going around.
                    constexpr float kProbe = 2.2f;
                    if (HeadingIsClear(eye, bearing, kProbe, goal, &player))
                    {
                        m_avoidSide = 0;
                    }
                    else
                    {
                        if (m_avoidSide == 0) m_avoidSide = (m_rng() & 1u) ? 1 : -1;
                        for (int step = 1; step <= 11; ++step)
                        {
                            const float a = WrapDegrees(bearing + static_cast<float>(m_avoidSide * step) * 15.0f);
                            if (HeadingIsClear(eye, a, kProbe, goal, &player)) { goalYaw = a; break; }
                        }
                    }
                }
            }

            if (goal)
            {
                // Ease toward the goal like a hand on a mouse: a fraction of the
                // remaining error per tick, capped, in whole pixels.
                const float perPixel = std::max(controller->GetLookDegreesPerPixel(), 1e-3f);
                const float dYaw = WrapDegrees(goalYaw - yaw);
                const float dPitch = goalPitch - pitch;
                auto toPixels = [&](float degrees, float sign)
                {
                    float px = sign * degrees / perPixel * 0.35f;
                    px = std::clamp(px, -60.0f, 60.0f);
                    if (std::fabs(px) < 1.0f && std::fabs(degrees) > perPixel * 0.5f)
                    {
                        px = px < 0.0f ? -1.0f : 1.0f; // finish the last pixel
                    }
                    return std::round(px);
                };
                // yaw change = -deltaX * perPixel  ->  deltaX = -yaw / perPixel
                frame.lookX = toPixels(dYaw, -1.0f);
                frame.lookY = toPixels(dPitch, -1.0f);

                if (walking && state == GameState::Playing)
                {
                    if (forwardBit >= 0 && std::fabs(dYaw) < 30.0f)
                    {
                        down |= 1u << forwardBit;
                        // Stuck against something the probes missed: hop and switch sides.
                        const glm::vec3 moved = eye - m_lastPosition;
                        m_stuckTicks = glm::dot(moved, moved) < 1e-5f ? m_stuckTicks + 1 : 0;
                        if (m_stuckTicks > 45)
                        {
                            m_avoidSide = m_avoidSide == 0 ? 1 : -m_avoidSide;
                            m_jumpTicks = 6;
                            m_stuckTicks = 0;
                        }
                    }
                    if (m_jumpTicks > 0 && jumpBit >= 0)
                    {
                        down |= 1u << jumpBit;
                        --m_jumpTicks;
                    }
                }
                else if (!walking && state == GameState::Playing && fireBit >= 0)
                {
                    m_stuckTicks = 0;
                    // Fire once settled on the target; tap rather than hold so
                    // semi-automatic weapons see a fresh press every shot.
                    const float settled = std::hypot(dYaw, dPitch);
                    if (m_fireCooldownTicks > 0)
                    {
                        --m_fireCooldownTicks;
                    }
                    else if (settled < 0.6f && !m_fireDownLastTick)
                    {
                        down |= 1u << fireBit;
                        m_fireCooldownTicks = 5 + static_cast<int>(m_rng() % 4);
                    }
                }
            }
            m_lastPosition = eye;
        }

        frame.down = down;
        frame.pressed = down & ~m_lastDown;
        frame.released = m_lastDown & ~down;
        m_fireDownLastTick = fireBit >= 0 && (down & (1u << fireBit));
        m_lastDown = down;
        return frame;
    }
}
