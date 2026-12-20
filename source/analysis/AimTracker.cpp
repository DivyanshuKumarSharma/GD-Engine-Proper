#include "analysis/AimTracker.h"

#include "analysis/AimMath.h"

#include "course/CourseDirector.h"
#include "targets/KnockTargetComponent.h"
#include "targets/TargetComponent.h"
#include "weapon/ShootingController.h"

#include <eng.h>

#include <glm/geometric.hpp>

#include <algorithm>
#include <cmath>
#include <iomanip>
#include <numeric>
#include <sstream>

namespace game
{
    namespace
    {
        void CollectLiveTargets(eng::GameObject* object, std::vector<glm::vec3>& out)
        {
            if (!object || !object->IsAlive())
            {
                return;
            }
            if (auto* target = object->GetComponent<TargetComponent>(); target && !target->IsConsumed())
            {
                out.push_back(object->GetWorldPosition());
            }
            else if (auto* knock = object->GetComponent<KnockTargetComponent>(); knock && !knock->HasFired())
            {
                out.push_back(object->GetWorldPosition());
            }
            for (const auto& child : object->GetChildren())
            {
                CollectLiveTargets(child.get(), out);
            }
        }

        template <typename T>
        double Median(std::vector<T> values)
        {
            if (values.empty()) return 0.0;
            std::sort(values.begin(), values.end());
            const std::size_t n = values.size();
            return n % 2 ? static_cast<double>(values[n / 2])
                         : 0.5 * (static_cast<double>(values[n / 2 - 1]) + static_cast<double>(values[n / 2]));
        }

        double Round(double v, int digits)
        {
            const double scale = std::pow(10.0, digits);
            return std::round(v * scale) / scale;
        }
    }

    AimTracker::AimTracker(eng::Scene* scene, CourseDirector* director)
        : m_scene(scene), m_director(director)
    {
        if (m_director && m_director->Shooting())
        {
            m_director->Shooting()->onShotResolved.Connect([this](const ShotOutcome& shot) { OnShot(shot); });
        }
    }

    float AimTracker::AngleToPointDegrees(const glm::vec3& origin, const glm::vec3& direction,
                                          const glm::vec3& point)
    {
        return aim::AngleToPointDegrees(origin, direction, point);
    }

    glm::vec2 AimTracker::ViewPlaneOffset(const glm::vec3& direction, const glm::vec3& centre,
                                          const glm::vec3& hitPoint)
    {
        glm::vec3 forward = glm::length(direction) > 1e-6f ? glm::normalize(direction) : glm::vec3(0, 0, -1);
        glm::vec3 worldUp(0.0f, 1.0f, 0.0f);
        if (std::fabs(glm::dot(forward, worldUp)) > 0.99f)
        {
            worldUp = glm::vec3(0.0f, 0.0f, -1.0f); // looking straight up/down
        }
        const glm::vec3 right = glm::normalize(glm::cross(forward, worldUp));
        const glm::vec3 up = glm::cross(right, forward);
        const glm::vec3 offset = hitPoint - centre;
        return glm::vec2(glm::dot(offset, right), glm::dot(offset, up));
    }

    void AimTracker::Update()
    {
        if (!m_director)
        {
            return;
        }
        const GameState state = m_director->State();
        if (state == GameState::Playing && m_lastState == GameState::Countdown)
        {
            m_drillStartTime = m_director->RunTimeSeconds();
            m_lastKillTime = m_drillStartTime;
            m_awaitingFirstShot = true;
        }
        m_lastState = state;
    }

    void AimTracker::OnShot(const ShotOutcome& shot)
    {
        const double now = m_director ? m_director->RunTimeSeconds() : 0.0;
        ++m_shots;
        if (m_awaitingFirstShot)
        {
            m_reactions.push_back(now - m_drillStartTime);
            m_awaitingFirstShot = false;
        }

        if (shot.hitInteractive && shot.object)
        {
            ++m_hits;
            if (auto* target = shot.object->GetComponent<TargetComponent>())
            {
                m_hitOffsets.push_back(ViewPlaneOffset(shot.direction, shot.object->GetWorldPosition(), shot.point));
                if (target->IsConsumed() && m_killed.insert(shot.object->GetId()).second)
                {
                    m_killIntervals.push_back(now - m_lastKillTime);
                    m_lastKillTime = now;
                }
            }
            return;
        }

        // A miss: how far off was it from the closest thing worth shooting?
        std::vector<glm::vec3> targets;
        if (m_scene)
        {
            CollectLiveTargets(m_scene->FindObjectByName("DrillRoot"), targets);
        }
        float best = -1.0f;
        for (const auto& t : targets)
        {
            const float a = AngleToPointDegrees(shot.origin, shot.direction, t);
            if (best < 0.0f || a < best) best = a;
        }
        if (best >= 0.0f)
        {
            m_missErrors.push_back(best);
        }
    }

    nlohmann::json AimTracker::Report() const
    {
        glm::vec2 bias(0.0f);
        for (const auto& o : m_hitOffsets) bias += o;
        if (!m_hitOffsets.empty()) bias /= static_cast<float>(m_hitOffsets.size());
        float spread = 0.0f;
        for (const auto& o : m_hitOffsets) spread += glm::dot(o - bias, o - bias);
        spread = m_hitOffsets.size() > 1 ? std::sqrt(spread / static_cast<float>(m_hitOffsets.size() - 1)) : 0.0f;

        return {
            { "schema", 1 },
            { "shots", m_shots },
            { "hits", m_hits },
            { "accuracy", m_shots ? Round(static_cast<double>(m_hits) / m_shots, 4) : 0.0 },
            { "kills", static_cast<int>(m_killIntervals.size()) },
            { "medianReactionSeconds", Round(Median(m_reactions), 3) },
            { "medianTimeBetweenKillsSeconds", Round(Median(m_killIntervals), 3) },
            { "medianMissErrorDegrees", Round(Median(m_missErrors), 2) },
            { "groupingBiasCm", { Round(bias.x * 100.0, 1), Round(bias.y * 100.0, 1) } },
            { "groupingSpreadCm", Round(spread * 100.0, 1) } };
    }

    std::string AimTracker::Summary() const
    {
        const auto r = Report();
        std::ostringstream s;
        s << std::fixed << std::setprecision(2)
          << r["hits"].get<int>() << "/" << r["shots"].get<int>() << " hits, reaction "
          << r["medianReactionSeconds"].get<double>() << " s, "
          << r["medianTimeBetweenKillsSeconds"].get<double>() << " s between kills, misses off by "
          << r["medianMissErrorDegrees"].get<double>() << " deg";
        const double bx = r["groupingBiasCm"][0].get<double>();
        const double by = r["groupingBiasCm"][1].get<double>();
        if (r["hits"].get<int>() > 0)
        {
            s << std::setprecision(1) << ", grouping " << std::fabs(by) << " cm " << (by < 0 ? "low" : "high")
              << " / " << std::fabs(bx) << " cm " << (bx < 0 ? "left" : "right");
        }
        return s.str();
    }
}
