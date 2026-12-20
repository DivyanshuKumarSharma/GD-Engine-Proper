#include "weapon/ShootingController.h"

#include "Player.h"
#include "stats/PlayerStats.h"
#include "targets/TargetComponent.h"

#include <eng.h>

#include <glm/geometric.hpp>

namespace game
{
    ShootingController::ShootingController(Player* player, PlayerStats* stats)
        : m_player(player)
        , m_stats(stats)
    {
    }

    void ShootingController::Update(float /*deltaTime*/)
    {
        if (!m_enabled || !m_player || !m_stats)
        {
            return;
        }

        // Fast automatics can queue several rounds in one frame; each is its own
        // closest-hit ray, so one round still registers at most one hit.
        Player::Shot shot;
        while (m_player->ConsumeShot(shot))
        {
            ResolveShot(shot.origin, shot.direction, shot.damage);
        }
    }

    void ShootingController::ResolveShot(const glm::vec3& origin, const glm::vec3& direction, float damage)
    {
        m_stats->RegisterShot();

        glm::vec3 unitDirection = direction;
        if (glm::dot(unitDirection, unitDirection) > 0.0f)
        {
            unitDirection = glm::normalize(unitDirection);
        }

        const glm::vec3 to = origin + unitDirection * m_range;
        const eng::RaycastHit hit =
            eng::Engine::GetInstance().GetPhysicsManager().Raycast(origin, to);

        ShotOutcome outcome;
        outcome.origin = origin;
        outcome.direction = unitDirection;

        if (!hit.hasHit || !hit.object || hit.object == static_cast<eng::GameObject*>(m_player))
        {
            onShotResolved.Emit(outcome);
            return;
        }
        outcome.hitSurface = true;
        outcome.point = hit.point;
        outcome.object = hit.object;

        bool interactive = false;

        if (auto* physics = hit.object->GetComponent<eng::PhysicsComponent>())
        {
            if (auto body = physics->GetRigidBody();
                body && body->GetType() == eng::BodyType::Dynamic)
            {
                body->ApplyImpulse(unitDirection * m_knockbackImpulse);
                interactive = true;
            }
        }

        if (auto* target = hit.object->GetComponent<TargetComponent>())
        {
            target->OnHit(hit.point, unitDirection, damage);
            interactive = true;
        }

        if (interactive)
        {
            m_stats->RegisterHit();
            onHitConfirmed.Emit(hit.point);
        }
        outcome.hitInteractive = interactive;
        onShotResolved.Emit(outcome);
    }
}
