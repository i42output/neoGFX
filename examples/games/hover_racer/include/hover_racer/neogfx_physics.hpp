/*
neogfx C++ App/Game Engine - Examples - Games - Hover Racer
Copyright(C) 2026 Leigh Johnston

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

#include <hover_racer/hover_racer.hpp>

#include <functional>
#include <memory>
#include <vector>

#include <neolib/task/i_event.hpp>
#include <neogfx/game/ecs.hpp>
#include <neogfx/game/entity_archetype.hpp>
#include <neogfx/game/game_world.hpp>

#include <hover_racer/race.hpp>

namespace hover_racer
{
    // The crafts' motion integrated by neoGFX's physics: each craft is an entity with a rigid_body (moved by
    // simple_physics_3d) and a box_collider_3d (collision_detector_3d's broadphase finds which crafts may be
    // touching); or by one of the physics engines neoGFX was built with (see neogfx/game/engine_physics.hpp), which moves 
    // the bodies (each craft a capsule, turned to its heading) and resolves their collisions, reporting the crafts touching. Each physics step (game_world::ApplyingPhysics) the race's controls give each body its acceleration; after
    // it (game_world::PhysicsApplied) the bodies are put back on the circuit (the hover constraint and the walls)
    // and crafts the detector reported are resolved. The ECS isn't threaded and the physics is pumped by
    // advance() (physics_pump::Step): simple_physics_3d::step() for the fixed steps each frame is owed.
    class neogfx_physics : public race::i_integrator
    {
    public:
        enum class engine
        {
            NeoGfx,     // simple_physics_3d and collision_detector_3d
            Jolt,       // jolt_physics_3d
            Bullet,     // bullet_physics_3d
            PhysX,      // physx_physics_3d
            Box3D       // box3d_physics_3d
        };
        // the engines neoGFX was built with (NeoGfx first)
        static std::vector<engine> const& available();
    public:
        neogfx_physics(engine aEngine = engine::NeoGfx);
        ~neogfx_physics();
    public:
        engine which() const;
    public:
        void restart(race& aRace) override;
        void advance(race& aRace, scalar aDelta_s) override;
    private:
        bool integrating() const;
        void create_bodies(race& aRace);
        void applying_physics();
        void physics_applied();
        void collision(ng::game::entity_id aFirst, ng::game::entity_id aSecond);
        std::optional<std::size_t> craft_of(ng::game::entity_id aEntity) const;
        // (an engine's crafts turned to their headings)
        void set_headings();
        template <typename Physics, typename Detector>
        void use();
    private:
        engine const iEngine;
        std::shared_ptr<ng::game::ecs> iEcs;
        std::function<void(std::uint32_t)> iStep;
        ng::game::entity_archetype const iArchetype;
        std::vector<ng::game::entity_id> iEntities;
        race* iRace = nullptr;
        bool iStepping = false;
        scalar iAccumulator = 0.0;
        race::collision_candidates iCandidates;
        neolib::sink iSink;
    };
}
