#pragma once

#include <glm/vec3.hpp>

#include <memory>

class btBroadphaseInterface;
class btDefaultCollisionConfiguration;
class btCollisionDispatcher;
class btSequentialImpulseConstraintSolver;
class btDiscreteDynamicsWorld;

namespace eng
{
    class RigidBody;
    class CollisionObject;
    class GameObject;

    struct RaycastHit
    {
        bool hasHit = false;
        glm::vec3 point = glm::vec3(0.0f);
        glm::vec3 normal = glm::vec3(0.0f);
        float distance = 0.0f;
        CollisionObject* collisionObject = nullptr; // the physics body that was hit
        GameObject* object = nullptr;               // its owning scene object, if any
    };

    class PhysicsManager
    {
    public:
        PhysicsManager();
        ~PhysicsManager();

        void Init();
        // Variable-step update: Bullet substeps internally at 60 Hz.
        void Update(float deltaTime);
        // Deterministic fixed tick: exactly one Bullet step of `stepSeconds`
        // (no interpolation, no substep accumulator), then contact dispatch.
        // The same sequence of Step() calls on a freshly reset world always
        // produces the same state on the same build.
        void Step(float stepSeconds);

        // Throw the dynamics world away and build an empty one, so broadphase
        // proxy ids, pair-cache order and solver state start from zero again.
        // Only legal when nothing is registered (destroy the scene first);
        // returns false and keeps the old world otherwise.
        bool ResetWorld();
        int GetObjectCount() const;

        void SetPaused(bool paused);
        bool IsPaused() const;

        void AddRigidBody(RigidBody* body);
        void RemoveRigidBody(RigidBody* body);

        // Closest-hit ray query against every collision object in the world.
        RaycastHit Raycast(const glm::vec3& from, const glm::vec3& to) const;

        btDiscreteDynamicsWorld* GetWorld();

    private:
        void Simulate(float timeStep, int maxSubsteps, float fixedTimeStep);
        void DispatchContacts();

        bool m_paused = false;
        std::unique_ptr<btBroadphaseInterface> m_broadphase;
        std::unique_ptr<btDefaultCollisionConfiguration> m_collisionConfig;
        std::unique_ptr<btCollisionDispatcher> m_dispatcher;
        std::unique_ptr<btSequentialImpulseConstraintSolver> m_solver;
        std::unique_ptr<btDiscreteDynamicsWorld> m_world;
    };
}