// physx_physics.hpp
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

#include <memory>

#include <neogfx/game/engine_physics.hpp>
#include <neogfx/game/physics_world.hpp>

namespace neogfx::game
{
    // NVIDIA PhysX (Apache 2.0; https://github.com/NVIDIA-Omniverse/PhysX) as the physics of an ECS: see engine_physics. (Built when
    // NEOGFX_PHYSICS_PHYSX is on: defines NEOGFX_PHYSICS_PHYSX.) Its rigid bodies are simulated on the CPU (its threads: the
    // hardware's, less one), or, if asked to (see use_gpu), PhysX was built with GPU support and one is present (see gpu()), on an
    // NVIDIA GPU (CUDA): only worth it for many thousands moving at once, as each step waits for it. PhysX has no cylinder: a
    // cylinder collider is a 16-sided prism.
    class physx_physics_3d : public engine_physics<box_collider_3d>
    {
    public:
        physx_physics_3d(i_ecs& aEcs);
        ~physx_physics_3d();
    public:
        // should those made from now on simulate on the GPU, if they can? (not unless asked to)
        static void use_gpu(bool aUseGpu);
        // are its rigid bodies simulated on the GPU?
        bool gpu() const;
        // (of its last step)
        physics_statistics const& statistics() const;
    public:
        const system_id& id() const override;
        const i_string& name() const override;
    protected:
        void create_body(engine_body const& aBody) override;
        void destroy_body(entity_id aEntity) override;
        void set_body_state(engine_body const& aBody) override;
        void add_force(entity_id aEntity, vec3f const& aForce) override;
        void set_gravity(vec3f const& aGravity) override;
        void simulate(float aTimeStep, std::vector<engine_contact>& aContacts) override;
        void get_body_state(engine_body& aBody) const override;
        bool body_asleep(entity_id aEntity) const override;
        void sleep_body(entity_id aEntity) override;
        void create_joint(engine_joint const& aJoint) override;
        void destroy_joint(entity_id aJoint) override;
        void update_joint(engine_joint const& aJoint) override;
    public:
        struct meta
        {
            static const neolib::uuid& id()
            {
                static const neolib::uuid sId = { 0x686b24b5, 0xb68a, 0x4139, 0x80bb, { 0xc1, 0x1e, 0xd1, 0x5c, 0x0a, 0x37 } };
                return sId;
            }
            static const i_string& name()
            {
                static const string sName = "PhysX (3D)";
                return sName;
            }
        };
    private:
        struct engine;
        std::unique_ptr<engine> iEngine;
    };
}
