// engine_physics.hpp
/*
  neogfx C++ App/Game Engine
  Copyright (c) 2026 Leigh Johnston.  All Rights Reserved.

  This program is free software: you can redistribute it and / or modify
  it under the terms of the GNU General Public License as published by
  the Free Software Foundation, either version 3 of the License, or
  (at your option) any later version.

  This program is distributed in the hope that it will be useful,
  but WITHOUT ANY WARRANTY; without even the implied warranty of
  MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
  GNU General Public License for more details.

  You should have received a copy of the GNU General Public License
  along with this program.  If not, see <http://www.gnu.org/licenses/>.
*/

#pragma once

#include <neogfx/neogfx.hpp>

#include <algorithm>
#include <cmath>
#include <mutex>
#include <optional>
#include <unordered_map>
#include <unordered_set>
#include <vector>

#include <neogfx/core/event.hpp>
#include <neogfx/game/system.hpp>
#include <neogfx/game/entity_info.hpp>
#include <neogfx/game/box_collider.hpp>
#include <neogfx/game/rigid_body.hpp>
#include <neogfx/game/joint.hpp>
#include <neogfx/game/physics.hpp>
#include <neogfx/game/time.hpp>
#include <neogfx/game/clock.hpp>
#include <neogfx/game/game_world.hpp>

// Physics engines as ECS systems (instead of simple_physics_3d/2d): jolt_physics_3d, bullet_physics_3d, physx_physics_3d,
// box3d_physics_3d and box2d_physics_2d, each built when its CMake option is on (NEOGFX_PHYSICS_JOLT etc.: see BUILDING) and defining NEOGFX_PHYSICS_<ENGINE>.
// They take the same components (rigid_body, and box_collider_3d (its shape: see collider_shape) or box_collider_2d) and are
// pumped as simple_physics is (game_world::physics_pump(): apply() or step(), firing game_world's ApplyingPhysics and
// PhysicsApplied); the engine moves the bodies and resolves their collisions, firing Collision and Contact (as
// collision_detector_3d's) for each pair touching after a step.
//   An entity with a collider and a rigid body is dynamic if its mass is positive, else kinematic (moved by its velocity and
// spin, not by collisions or gravity); one with a collider and no rigid body (e.g. a scene's: see scene_graph_canvas) is static,
// placed by its collider's transformation. (A dynamic or kinematic body's collider's transformation places the collider in the
// body.) A rigid body without a collider moves as simple_physics moves it. Colliders whose masks share a bit don't collide.
// Rigid bodies' angles are Euler angles (see rotation_matrix); their spin, the engines' angular velocity; their acceleration
// (turned by their angle) is applied as a force; universal gravitation (game_world) is applied as forces too.
//   3D: joints (entities with joint_3d components) join bodies, made in the engine once both their bodies are, and remade (or
// gone) with them.

namespace neogfx::game
{
    enum class engine_body_type
    {
        Static,
        Kinematic,
        Dynamic
    };

    // a body's shape as an engine sees it (in its body's space, scaled)
    struct engine_shape
    {
        enum class kind
        {
            Box,
            Sphere,
            Capsule,
            Cylinder,
            Convex,
            Mesh
        };
        kind type = kind::Box;
        vec3f centre;                               ///< (where it is in its body)
        vec4f rotation = vec4f{ 0.0f, 0.0f, 0.0f, 1.0f };   ///< (how it is turned in its body: a quaternion (x, y, z, w); a capsule's or cylinder's axis is its y)
        vec3f halfExtents;                          ///< Box (its rounding included)
        float radius = 0.0f;                        ///< Sphere, Capsule, Cylinder; Box: its rounding
        float halfHeight = 0.0f;                    ///< Capsule (to its ends' centres), Cylinder
        std::vector<vec3f> points;                  ///< Convex: its hull's points; Mesh: three per triangle (anticlockwise seen from outside); in its body's space
    };

    struct engine_body
    {
        entity_id entity = null_entity;
        engine_body_type type = engine_body_type::Static;
        float mass = 0.0f;
        std::uint64_t mask = 0u;
        engine_shape shape;
        vec3f position;
        vec4f orientation = vec4f{ 0.0f, 0.0f, 0.0f, 1.0f };   ///< (a quaternion (x, y, z, w))
        vec3f velocity;
        vec3f angularVelocity;
        bool reportContacts = true;     ///< (see box_collider_3d::reportContacts; engine_physics leaves out those not to be reported)
    };

    // a joint as an engine sees it (see joint_3d): its frames in its bodies' spaces (from their positions) and in the world (as they
    // were when it was made)
    struct engine_joint
    {
        entity_id entity = null_entity;
        entity_id first = null_entity;
        entity_id second = null_entity;
        joint_type type = joint_type::Ball;
        vec3f firstPoint;                           ///< (in the first body's space)
        vec4f firstAxes = vec4f{ 0.0f, 0.0f, 0.0f, 1.0f };
        vec3f secondPoint;                          ///< (in the second body's space)
        vec4f secondAxes = vec4f{ 0.0f, 0.0f, 0.0f, 1.0f };
        vec3f firstWorldPoint;                      ///< (in the world)
        vec4f firstWorldAxes = vec4f{ 0.0f, 0.0f, 0.0f, 1.0f };
        vec3f secondWorldPoint;
        vec4f secondWorldAxes = vec4f{ 0.0f, 0.0f, 0.0f, 1.0f };
        float swing = -1.0f;                        ///< (a negative swing, or a lower twist above the upper: no limit)
        float lowerTwist = 1.0f;
        float upperTwist = -1.0f;
        vec4f target = vec4f{ 0.0f, 0.0f, 0.0f, 1.0f };
        float hertz = 0.0f;                         ///< (no spring at 0)
        float dampingRatio = 1.0f;
        float friction = 0.0f;
        bool swing_limited() const { return swing >= 0.0f; }
        bool twist_limited() const { return lowerTwist <= upperTwist; }
    };

    // two bodies touching: moving the first along normal by depth separates them
    struct engine_contact
    {
        entity_id first;
        entity_id second;
        vec3f normal;
        float depth;
    };

    // is a pair's contact reported? (one of them not reporting its contacts: only if the other moves and reports its own; see
    // box_collider_3d::reportContacts)
    inline bool contact_reported(engine_body const& aFirst, engine_body const& aSecond)
    {
        if (aFirst.reportContacts && aSecond.reportContacts)
            return true;
        if (aFirst.reportContacts)
            return aFirst.type != engine_body_type::Static;
        if (aSecond.reportContacts)
            return aSecond.type != engine_body_type::Static;
        return false;
    }

    namespace engine_physics_detail
    {
        inline vec4f normalized_quaternion(vec4f const& aQ)
        {
            auto const length = std::sqrt(aQ.x * aQ.x + aQ.y * aQ.y + aQ.z * aQ.z + aQ.w * aQ.w);
            return length > 0.0f ? vec4f{ aQ.x / length, aQ.y / length, aQ.z / length, aQ.w / length } : vec4f{ 0.0f, 0.0f, 0.0f, 1.0f };
        }

        // a rotation matrix (column major: aM[column][row]) as a quaternion
        template <typename Matrix>
        inline vec4f to_quaternion(Matrix const& aM)
        {
            auto const m = [&](int aRow, int aColumn) { return static_cast<float>(aM[aColumn][aRow]); };
            float const trace = m(0, 0) + m(1, 1) + m(2, 2);
            vec4f q;
            if (trace > 0.0f)
            {
                float const s = std::sqrt(trace + 1.0f) * 2.0f;
                q = vec4f{ (m(2, 1) - m(1, 2)) / s, (m(0, 2) - m(2, 0)) / s, (m(1, 0) - m(0, 1)) / s, 0.25f * s };
            }
            else if (m(0, 0) > m(1, 1) && m(0, 0) > m(2, 2))
            {
                float const s = std::sqrt(1.0f + m(0, 0) - m(1, 1) - m(2, 2)) * 2.0f;
                q = vec4f{ 0.25f * s, (m(0, 1) + m(1, 0)) / s, (m(0, 2) + m(2, 0)) / s, (m(2, 1) - m(1, 2)) / s };
            }
            else if (m(1, 1) > m(2, 2))
            {
                float const s = std::sqrt(1.0f + m(1, 1) - m(0, 0) - m(2, 2)) * 2.0f;
                q = vec4f{ (m(0, 1) + m(1, 0)) / s, 0.25f * s, (m(1, 2) + m(2, 1)) / s, (m(0, 2) - m(2, 0)) / s };
            }
            else
            {
                float const s = std::sqrt(1.0f + m(2, 2) - m(0, 0) - m(1, 1)) * 2.0f;
                q = vec4f{ (m(0, 2) + m(2, 0)) / s, (m(1, 2) + m(2, 1)) / s, 0.25f * s, (m(1, 0) - m(0, 1)) / s };
            }
            return normalized_quaternion(q);
        }

        // a quaternion as a rotation matrix (column major)
        inline mat33f to_rotation_matrix(vec4f const& aQ)
        {
            auto const q = normalized_quaternion(aQ);
            float const x = q.x, y = q.y, z = q.z, w = q.w;
            return mat33f{
                { 1.0f - 2.0f * (y * y + z * z), 2.0f * (x * y + z * w), 2.0f * (x * z - y * w) },
                { 2.0f * (x * y - z * w), 1.0f - 2.0f * (x * x + z * z), 2.0f * (y * z + x * w) },
                { 2.0f * (x * z + y * w), 2.0f * (y * z - x * w), 1.0f - 2.0f * (x * x + y * y) } };
        }

        // a rigid body's angles (see rotation_matrix: z * y * x) as a quaternion, and back
        inline vec4f euler_to_quaternion(vec3f const& aAngles)
        {
            return to_quaternion(rotation_matrix(aAngles));
        }

        inline vec3f quaternion_to_euler(vec4f const& aQ)
        {
            auto const m = to_rotation_matrix(aQ);
            auto const r = [&](int aRow, int aColumn) { return m[aColumn][aRow]; };
            float const sy = std::clamp(-r(2, 0), -1.0f, 1.0f);
            float const ay = std::asin(sy);
            if (std::abs(sy) < 0.99999f)
                return vec3f{ std::atan2(r(2, 1), r(2, 2)), ay, std::atan2(r(1, 0), r(0, 0)) };
            // (gimbal lock: x taken as 0)
            return vec3f{ 0.0f, ay, std::atan2(-r(0, 1), r(1, 1)) };
        }

        inline vec4f quaternion_multiply(vec4f const& aA, vec4f const& aB)
        {
            return vec4f{
                aA.w * aB.x + aA.x * aB.w + aA.y * aB.z - aA.z * aB.y,
                aA.w * aB.y - aA.x * aB.z + aA.y * aB.w + aA.z * aB.x,
                aA.w * aB.z + aA.x * aB.y - aA.y * aB.x + aA.z * aB.w,
                aA.w * aB.w - aA.x * aB.x - aA.y * aB.y - aA.z * aB.z };
        }

        inline vec3f rotate(vec4f const& aQ, vec3f const& aV)
        {
            return to_rotation_matrix(aQ) * aV;
        }

        // the rotation turning y to a direction
        inline vec4f y_to(vec3f const& aDirection)
        {
            auto const length = aDirection.magnitude();
            if (length <= 0.0f)
                return vec4f{ 0.0f, 0.0f, 0.0f, 1.0f };
            auto const d = aDirection / length;
            if (d.y < -0.999999f)
                return vec4f{ 1.0f, 0.0f, 0.0f, 0.0f };
            // (half way between y and d)
            vec3f const axis{ d.z, 0.0f, -d.x };    // y x d
            return normalized_quaternion(vec4f{ axis.x, axis.y, axis.z, 1.0f + d.y });
        }

        // a transformation as a translation, rotation and scale (no shear; a mirroring: a negative x scale)
        struct placement
        {
            vec3f translation;
            vec4f rotation = vec4f{ 0.0f, 0.0f, 0.0f, 1.0f };
            vec3f scale = vec3f{ 1.0f, 1.0f, 1.0f };
        };

        inline placement decompose(std::optional<mat44f> const& aTransformation)
        {
            placement result;
            if (!aTransformation)
                return result;
            auto const& t = *aTransformation;
            vec3f columns[3];
            for (int c = 0; c < 3; ++c)
            {
                columns[c] = vec3f{ t[c][0], t[c][1], t[c][2] };
                result.scale[c] = columns[c].magnitude();
                if (result.scale[c] > 0.0f)
                    columns[c] = columns[c] / result.scale[c];
            }
            if (columns[0].dot(columns[1].cross(columns[2])) < 0.0f)
            {
                result.scale.x = -result.scale.x;
                columns[0] = -columns[0];
            }
            result.rotation = to_quaternion(mat33f{ 
                { columns[0].x, columns[0].y, columns[0].z }, 
                { columns[1].x, columns[1].y, columns[1].z }, 
                { columns[2].x, columns[2].y, columns[2].z } });
            result.translation = vec3f{ t[3][0], t[3][1], t[3][2] };
            return result;
        }

        // a 3D collider's shape, scaled and placed (in its body's space: see engine_physics)
        inline engine_shape to_engine_shape(box_collider_3d const& aCollider, placement const& aPlacement, bool aMovable)
        {
            engine_shape result;
            auto const& s = aPlacement.scale;
            float const maxScale = std::max({ std::abs(s.x), std::abs(s.y), std::abs(s.z) });
            float const radius = aCollider.radius * maxScale;
            auto const scaled = [&](vec3f const& aPoint) { return vec3f{ aPoint.x * s.x, aPoint.y * s.y, aPoint.z * s.z }; };
            result.centre = aPlacement.translation;
            result.rotation = aPlacement.rotation;
            auto const& hull = aCollider.hull;
            auto const offset = [&](vec3f const& aCentre, vec4f const& aRotation)
            {
                result.centre = result.centre + rotate(aPlacement.rotation, aCentre);
                result.rotation = quaternion_multiply(aPlacement.rotation, aRotation);
            };
            switch (aCollider.shape)
            {
            case collider_shape::Box:
                {
                    auto const box = aCollider.untransformedAabb ? *aCollider.untransformedAabb : to_aabb(hull);
                    auto const min = scaled(box.min);
                    auto const max = scaled(box.max);
                    result.type = engine_shape::kind::Box;
                    result.halfExtents = vec3f{ std::abs(max.x - min.x), std::abs(max.y - min.y), std::abs(max.z - min.z) } / 2.0f +
                        vec3f{ radius, radius, radius };
                    result.radius = radius;
                    offset((min + max) / 2.0f, vec4f{ 0.0f, 0.0f, 0.0f, 1.0f });
                }
                break;
            case collider_shape::Cylinder:
                {
                    auto const a = hull.empty() ? vec3f{} : scaled(hull[0]);
                    auto const b = hull.size() > 1u ? scaled(hull[1]) : a;
                    result.type = engine_shape::kind::Cylinder;
                    result.radius = std::max(radius, 0.0005f);
                    result.halfHeight = std::max((b - a).magnitude() / 2.0f, 0.0005f);
                    offset((a + b) / 2.0f, y_to(b - a));
                }
                break;
            case collider_shape::Hull:
                if (hull.size() == 1u)
                {
                    result.type = engine_shape::kind::Sphere;
                    result.radius = std::max(radius, 0.0005f);
                    offset(scaled(hull[0]), vec4f{ 0.0f, 0.0f, 0.0f, 1.0f });
                    break;
                }
                if (hull.size() == 2u)
                {
                    auto const a = scaled(hull[0]);
                    auto const b = scaled(hull[1]);
                    result.type = engine_shape::kind::Capsule;
                    result.radius = std::max(radius, 0.0005f);
                    result.halfHeight = std::max((b - a).magnitude() / 2.0f, 0.0005f);
                    offset((a + b) / 2.0f, y_to(b - a));
                    break;
                }
                [[fallthrough]];
            case collider_shape::Triangles:
                {
                    // (a mesh can't move in the engines: its convex hull, if it does)
                    result.type = aCollider.shape == collider_shape::Triangles && !aMovable ? engine_shape::kind::Mesh : engine_shape::kind::Convex;
                    result.radius = radius;
                    bool const mirrored = s.x * s.y * s.z < 0.0f;
                    for (std::size_t i = 0u; i < hull.size(); ++i)
                    {
                        // (a mirrored triangle's turned back the right way out)
                        std::size_t const j = mirrored && result.type == engine_shape::kind::Mesh && i % 3u != 0u ? (i % 3u == 1u ? i + 1u : i - 1u) : i;
                        if (j < hull.size())
                            result.points.push_back(aPlacement.translation + rotate(aPlacement.rotation, scaled(hull[j])));
                    }
                    if (result.type == engine_shape::kind::Mesh)
                        result.points.resize(result.points.size() / 3u * 3u);
                    // (points in the body's space: no further placement)
                    result.centre = vec3f{};
                    result.rotation = vec4f{ 0.0f, 0.0f, 0.0f, 1.0f };
                }
                break;
            }
            return result;
        }

        // a 2D collider's shape (its hull's box), scaled and placed
        inline engine_shape to_engine_shape(box_collider_2d const& aCollider, placement const& aPlacement, bool)
        {
            engine_shape result;
            auto const box = aCollider.untransformedAabb ? *aCollider.untransformedAabb : to_aabb_2d(aCollider.hull.begin(), aCollider.hull.end());
            auto const& s = aPlacement.scale;
            vec3f const min{ box.min.x * s.x, box.min.y * s.y, 0.0f };
            vec3f const max{ box.max.x * s.x, box.max.y * s.y, 0.0f };
            result.type = engine_shape::kind::Box;
            result.halfExtents = vec3f{ std::abs(max.x - min.x) / 2.0f, std::abs(max.y - min.y) / 2.0f, 0.0f };
            result.centre = aPlacement.translation + rotate(aPlacement.rotation, (min + max) / 2.0f);
            result.rotation = aPlacement.rotation;
            return result;
        }
    }

    template <typename ColliderType>
    class engine_physics : public game::system<rigid_body, ColliderType>
    {
    private:
        using base_type = game::system<rigid_body, ColliderType>;
    public:
        define_event(Collision, collision, entity_id, entity_id)
        // after each Collision: how far (depth) and which way (normal: a unit vector) the first entity would have to move to
        // touch the second without overlapping it
        define_event(Contact, contact, entity_id, entity_id, vec3 const&, scalar)
    public:
        using typename base_type::cannot_apply;
        using collider_type = ColliderType;
    public:
        engine_physics(i_ecs& aEcs);
        ~engine_physics();
    public:
        // steps up to the system time (when game_world::physics_pump() is physics_pump::Event)
        bool apply() override;
        // advances the world clock by aSteps time steps (when game_world::physics_pump() is physics_pump::Step)
        bool step(std::uint32_t aSteps = 1u);
    public:
        bool universal_gravitation_enabled() const;
        void enable_universal_gravitation();
        void disable_universal_gravitation();
    public:
        // (a body put to sleep (e.g. one placed at rest): still until something moving touches it, or the game moves it; done at the
        // next step, when it's made if it isn't yet; by the engines that can (see sleep_body))
        void put_to_sleep(entity_id aEntity);
    protected:
        // the engine's part, from the physics thread (or any, if the ECS has no threads), between steps
        virtual void create_body(engine_body const& aBody) = 0;
        virtual void destroy_body(entity_id aEntity) = 0;
        // (a body moved by the game (teleported), or a kinematic body's velocities)
        virtual void set_body_state(engine_body const& aBody) = 0;
        virtual void add_force(entity_id aEntity, vec3f const& aForce) = 0;
        virtual void set_gravity(vec3f const& aGravity) = 0;
        // joints (3D), made after their bodies are and gone before them; their springs and friction changed (update_joint)
        virtual void create_joint(engine_joint const& aJoint) { (void)aJoint; }
        virtual void destroy_joint(entity_id aJoint) { (void)aJoint; }
        virtual void update_joint(engine_joint const& aJoint) { (void)aJoint; }
        // one step: the pairs touching after it in aContacts
        virtual void simulate(float aTimeStep, std::vector<engine_contact>& aContacts) = 0;
        // position, orientation, velocity and angular velocity
        virtual void get_body_state(engine_body& aBody) const = 0;
        // (asleep in the engine (not moving, its velocities zero): not read back while the game's rigid body is as last read)
        virtual bool body_asleep(entity_id aEntity) const { (void)aEntity; return false; }
        // (put to sleep: see put_to_sleep)
        virtual void sleep_body(entity_id aEntity) { (void)aEntity; }
        // (the derived engine destroying its world: the bodies (and joints) it had are forgotten)
        void forget_bodies();
    private:
        void synchronize_joints();
        void drop_joints(entity_id aBody);
        bool step_until(step_time aTime);
        void synchronize(float aTimeStep);
        void read_back();
        engine_body desired(entity_id aEntity, collider_type const& aCollider, rigid_body const* aRigidBody) const;
        static void state_of(rigid_body const& aRigidBody, engine_body& aBody);   ///< (its position, orientation and velocities)
    private:
        neolib::ecs::time& iTime;
        neolib::ecs::clock& iWorldClock;
        game_world& iGameWorld;
        physics& iPhysicalConstants;
        neolib::ecs::component<neolib::ecs::entity_info>& iInfos;
        neolib::ecs::component<rigid_body>& iRigidBodies;
        neolib::ecs::component<collider_type>& iColliders;
        struct tracked
        {
            engine_body body;
            collider_type collider;     ///< (as its body was made, or last changed, from: unchanged, its shape isn't made again)
            bool present;
            vec4f reported = vec4f{};   ///< (its orientation as the engine last gave it: unchanged, its angle is too)
            std::optional<vec3f> angle; ///< (its rigid body's angle as last read back, or sent: unchanged, its orientation is too)
        };
        std::unordered_map<entity_id, tracked> iBodies;
        struct tracked_joint
        {
            joint_3d joint;     ///< (as it was made, or last changed)
            engine_joint made;
            bool present;
        };
        std::unordered_map<entity_id, tracked_joint> iJoints;
        std::optional<vec3f> iGravity;
        std::vector<engine_contact> iContacts;
        std::mutex iToSleepMutex;
        std::unordered_set<entity_id> iToSleep;    ///< (to be put to sleep, at the next step: see put_to_sleep)
    };
}
