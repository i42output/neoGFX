// simple_physics.hpp
/*
  neogfx C++ App/Game Engine
  Copyright (c) 2018, 2020 Leigh Johnston.  All Rights Reserved.
  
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

#include <neogfx/core/event.hpp>
#include <neogfx/game/system.hpp>
#include <neogfx/game/collision_detector.hpp>
#include <neogfx/game/entity_info.hpp>
#include <neogfx/game/box_collider.hpp>
#include <neogfx/game/rigid_body.hpp>
#include <neogfx/game/physics.hpp>
#include <neogfx/game/time.hpp>
#include <neogfx/game/clock.hpp>
#include <neogfx/game/game_world.hpp>

#include <memory>
#include <mutex>
#include <vector>

namespace neogfx::game
{
    template <typename ColliderType> struct collision_detector_type {};
    template <> struct collision_detector_type<box_collider_2d> { using detector = collision_detector_2d; };
    template <> struct collision_detector_type<box_collider_3d> { using detector = collision_detector_3d; };
    template <typename ColliderType>
    using collision_detector_t = typename collision_detector_type<ColliderType>::detector;

    template <typename ColliderType>
    class simple_physics : public game::system<rigid_body, ColliderType>
    {
    private:
        using base_type = game::system<rigid_body, ColliderType>;
    public:
        using typename base_type::cannot_apply;
        using collider_type = ColliderType;
    public:
        simple_physics(i_ecs& aEcs);
        ~simple_physics();
    public:
        const system_id& id() const override;
        const i_string& name() const override;
    public:
        // steps up to the system time (when game_world::physics_pump() is physics_pump::Event)
        bool apply() override;
        // advances the world clock by aSteps time steps (when game_world::physics_pump() is physics_pump::Step);
        // as with apply(), call from the system's thread (or any thread if the ECS has no threads)
        bool step(std::uint32_t aSteps = 1u);
    public:
        bool universal_gravitation_enabled() const;
        // (a body put to sleep (e.g. one placed at rest): as one falling asleep, at the end of the next step, if it can sleep (with
        // mass and a collider, not jointed, not accelerating itself), on what it touches then; 3D)
        void put_to_sleep(entity_id aEntity);
        void enable_universal_gravitation();
        void disable_universal_gravitation();
    public:
        // Collision response (3D; off by default, e.g. for a game that resolves its own collisions): each step, colliding bodies
        // (see collision_detector::Contact) are pushed apart (by their masses: an entity without a rigid body (e.g. a scene's 
        // collider) or a massless one isn't moved) and their speed into each other is stopped, aRestitution of it bounced back
        // (0: none, 1: all), and their speed along each other slowed by friction (aFriction: the Coulomb coefficient).
        //   3D: bodies joined by joints (see joint_3d) move as rigid bodies do (about their centres of mass, with their colliders'
        // inertia), held by their joints and, with collision response, turned by what they touch where they touch it.
        //   3D: with collision response, a body at rest on something sleeps (costing next to nothing) until something moving
        // touches it, the game changes it, what it rests on goes, or a collider without a rigid body is added (see simple_physics.cpp:
        // sleeping).
        bool collision_response_enabled() const;
        void enable_collision_response(float aRestitution = 0.0f, float aFriction = 0.5f);
        void disable_collision_response();
    public:
        void yield_after(std::chrono::duration<double, std::milli> aTime);
    private:
        bool step_until(step_time aTime);
        struct contact
        {
            entity_id first;
            entity_id second;
            vec3f normal;
            float depth;
        };
        void respond(std::vector<contact> const& aContacts, float aElapsed);
        void gather_jointed();
        void write_back_jointed();
        struct jointed;     // (3D: the bodies joints join, and the joints: see simple_physics.cpp)
        struct sleeping;    // (3D: bodies at rest, asleep: see simple_physics.cpp)
        struct contacts;    // (3D: where pairs touched the step before, and how hard: see simple_physics.cpp)
    public:
        struct meta
        {
            static const neolib::uuid& id()
            {
                if constexpr (std::is_same_v<ColliderType, box_collider_2d>)
                {
                    static const neolib::uuid sId = { 0x49443e26, 0x762e, 0x4517, 0xbbb8,{ 0xc3, 0xd6, 0x95, 0x7b, 0xe9, 0xd4 } };
                    return sId;
                }
                else if constexpr (std::is_same_v<ColliderType, box_collider_3d>)
                {
                    static const neolib::uuid sId = { 0x79b3adca, 0xbdab, 0x4d38, 0xa0eb, { 0xb5, 0x91, 0x4a, 0xb0, 0x24, 0x3e } };
                    return sId;
                }
            }
            static const i_string& name()
            {
                if constexpr (std::is_same_v<ColliderType, box_collider_2d>)
                {
                    static const string sName = "Simple Physics (2D)";
                    return sName;
                }
                else
                {
                    static const string sName = "Simple Physics (3D)";
                    return sName;
                }
            }
        };
    private:
        std::chrono::duration<double, std::milli> iYieldTime = std::chrono::duration<double, std::milli>{ 1.0 };
        neolib::ecs::time& iTime;
        neolib::ecs::clock& iWorldClock;
        game_world& iGameWorld;
        collision_detector_t<ColliderType>& iCollisionDetector;
        physics& iPhysicalConstants;
        neolib::ecs::component<neolib::ecs::entity_info>& iInfos;
        neolib::ecs::component<rigid_body>& iRigidBodies;
        neolib::ecs::component<collider_type>& iColliders;
        struct response
        {
            float restitution;
            float friction;
        };
        std::optional<response> iResponse;
        std::mutex iContactsMutex;
        std::vector<contact> iContacts;
        std::unique_ptr<jointed> iJointed;
        std::unique_ptr<sleeping> iSleeping;
        std::unique_ptr<contacts> iContactCache;
        neolib::sink iSink;
    };

    using simple_physics_2d = simple_physics<box_collider_2d>;
    using simple_physics_3d = simple_physics<box_collider_3d>;
}